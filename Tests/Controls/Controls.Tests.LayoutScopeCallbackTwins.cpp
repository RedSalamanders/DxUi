#include "Controls.Tests.LayoutScopeCallbackTwins.h"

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
#include <cwchar>
#include <format>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <typeinfo>
#include <vector>

// Layout invalidation scopes (W6.3) with application callbacks that assign: randomized twin scenes, one with layout scopes on and
// one off (the eager pass), each step applying the same operations (edits, assigners armed to assign from a content preparation, a
// size callback, a MeasureOverride, a paint or an owner's layout, visibility, widths, application measures, failing measurements,
// reparenting into a PageHost, FlexPanel options) under a plain or a FlexPanel root. After each step both settle; where their
// bounds or measure answers differ, both are laid out again from an eager invalidation of every control (a full relayout) and
// each is compared with its own: a scoped world that differs from it is wrong. The scoped world takes no more turns than the
// eager one. DXUI_LAYOUT_TWINS_STEPS, _SEEDS and _SEED widen or replay a run; _TRACE=1|2 prints each step; _VERIFY=1 turns the
// Debug verification on in the scoped world.
namespace
{
using namespace DxUi;

void Print(const std::string& text)
{
    std::cerr << text << std::flush;
}

[[nodiscard]] std::string Rect(const D2D1_RECT_F& r)
{
    return std::format("({}, {}, {}, {})", r.left, r.top, r.right, r.bottom);
}

[[nodiscard]] bool SameRect(const D2D1_RECT_F& a, const D2D1_RECT_F& b) noexcept
{
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

[[nodiscard]] uint64_t EnvNumber(const wchar_t* name, uint64_t fallback)
{
    wchar_t value[32]{};
    if (GetEnvironmentVariableW(name, value, static_cast<DWORD>(std::size(value))) > 0u)
        return std::wcstoull(value, nullptr, 0);
    return fallback;
}

#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
struct View
{
    GraphicsFixture graphics;
    std::shared_ptr<GraphicsDevice> device;
    EmbeddedHost view;
    UINT width              = 800u;
    UINT height             = 600u;
    float dpi               = 96.0f;
    uint64_t failedPrepares = 0u;
    HRESULT lastFailure     = S_OK;
    View()
    {
        RequireSucceeded(graphics.Create(), "W6.3 twins WARP fixture");
        RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "W6.3 twins graphics pool");
        RequireSucceeded(view.Attach(device, StoppedTestClock()), "W6.3 twins embedded attach");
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
        const HRESULT hr = view.Prepare(width, height, dpi);
        if (FAILED(hr))
        {
            ++failedPrepares;
            lastFailure = hr;
            if (failedPrepares <= 5u)
                std::cerr << std::format("      [W6.3 twins] Prepare failed {:#x} ({} prepare)\n",
                                         static_cast<uint32_t>(hr),
                                         Detail::LayoutScopePruningEnabled() ? "scoped" : "eager");
        }
    }
    // Turns until the view asks for nothing more, at most `limit`.
    int Settle(int limit = 16)
    {
        const bool trace = EnvNumber(L"DXUI_LAYOUT_TWINS_TRACE", 0u) > 2u;
        for (int turn = 0; turn < limit; ++turn)
        {
            const Detail::WorkCounterScope scope;
            Prepare();
            if (trace)
                std::cerr << std::format("        turn {} ({}): visits {}, arrangements {}, measures {}, cutoffs {}\n",
                                         turn + 1,
                                         Detail::LayoutScopePruningEnabled() ? "scoped" : "eager",
                                         scope.Delta().frame.treeVisitsPreparation,
                                         scope.Delta().layout.intrinsicArrangements,
                                         scope.Delta().layout.measureOverrideExecutions,
                                         scope.Delta().layout.measureCutoffs);
            if (! view.NeedsPreparation())
                return turn + 1;
        }
        return limit;
    }
};
#pragma warning(pop)

constexpr std::array<const wchar_t*, 6> kTexts{L"A",
                                               L"Value 1",
                                               L"Value 2",
                                               L"A longer caption for this control",
                                               L"A caption long enough to wrap at a narrow width, twice over at the very least",
                                               L"Two lines\nof text"};

// ------------------------------------------------------------------------------------------------------------------------------
// The randomized twin scenes with assigning callbacks.
// ------------------------------------------------------------------------------------------------------------------------------
struct World;

enum class Hook : uint8_t
{
    Content,
    Size,
    Measure,
    Paint,
    Count
};
[[nodiscard]] const char* HookName(Hook hook) noexcept
{
    switch (hook)
    {
        case Hook::Content: return "content";
        case Hook::Size: return "size";
        case Hook::Measure: return "measure";
        case Hook::Paint: return "paint";
        case Hook::Count: break;
    }
    return "?";
}

void AssignTarget(World& world, size_t target, uint32_t value);

#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
// An application control that, once armed, assigns a target of its world from one callback.
class Assigning final : public Control
{
public:
    World* world           = nullptr;
    Hook hook              = Hook::Content;
    size_t target          = 0u;
    uint32_t value         = 0u;
    mutable bool armed     = false;
    mutable uint64_t fired = 0u;
    int self               = 1;
    explicit Assigning(Hook kind) noexcept : hook(kind)
    {
        if (hook == Hook::Content)
            EnableContentPreparation();
    }
    void SetSelf(int v) noexcept
    {
        Assign(self, v, Affects::Layout);
    }
    void Arm(size_t newTarget, uint32_t newValue) noexcept
    {
        target = newTarget;
        value  = newValue;
        armed  = true;
        switch (hook)
        {
            case Hook::Content: RequestContentPreparation(true); break;
            case Hook::Size:
            case Hook::Measure: SetSelf(self % 3 + 1); break;
            case Hook::Paint: RequestInvalidate(); break;
            case Hook::Count: break;
        }
    }
    void Paint(ControlHost&) const override
    {
        if (hook == Hook::Paint)
            Fire();
    }

protected:
    [[nodiscard]] HRESULT PrepareContent(ControlHost&) noexcept override
    {
        if (hook == Hook::Content)
            Fire();
        return S_OK;
    }
    void OnBoundsChanged() noexcept override
    {
        Control::OnBoundsChanged();
        if (hook == Hook::Size)
            Fire();
    }
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext&, const LayoutConstraints& constraints, DesiredSize& result) const override
    {
        if (hook == Hook::Measure)
            Fire();
        result.sizeDip = D2D1::SizeF((std::min)(constraints.maximumWidthDip.value_or(60.0f), 60.0f), 8.0f * static_cast<float>(self));
        return S_OK;
    }

private:
    void Fire() const noexcept;
};

// An application intrinsic owner: stacks its children at its own width, and once armed assigns from its layout.
class AssigningOwner final : public Panel
{
public:
    World* world   = nullptr;
    size_t target  = 0u;
    uint32_t value = 0u;
    bool armed     = false;
    uint64_t fired = 0u;
    AssigningOwner()
    {
        EnableIntrinsicLayout();
    }
    void Arm(size_t newTarget, uint32_t newValue) noexcept
    {
        target = newTarget;
        value  = newValue;
        armed  = true;
        RequestIntrinsicLayout();
    }

protected:
    void OnBoundsChanged() noexcept override
    {
        Panel::OnBoundsChanged();
        RequestIntrinsicLayout();
    }
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const override
    {
        const float width = constraints.maximumWidthDip.value_or(200.0f);
        float height      = 0.0f;
        for (size_t index = 0u; index < GetLogicalChildCount(); ++index)
            if (const Control* child = GetLogicalChild(index); child && child->IsVisible())
            {
                DesiredSize size;
                const HRESULT hr = child->Measure(context, LayoutConstraints::AtMost(width, std::nullopt), size);
                if (FAILED(hr))
                    return hr;
                height += size.sizeDip.height;
            }
        result.sizeDip = D2D1::SizeF(width, height);
        return S_OK;
    }
    HRESULT PrepareIntrinsicLayout(const MeasureContext& context) noexcept override;
};

class Flaky final : public Control
{
public:
    bool fail      = false;
    int generation = 0;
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
            return E_FAIL;
        result.sizeDip = D2D1::SizeF((std::min)(constraints.maximumWidthDip.value_or(40.0f), 40.0f), 12.0f);
        return S_OK;
    }
};

struct World
{
    std::unique_ptr<View> view;
    Control* root = nullptr;
    std::vector<Control*> all;     // every control the script created, in creation order (same in both worlds)
    std::vector<bool> dead;        // destroyed (a PageHost replaced its page)
    std::vector<Panel*> parentOf;  // the parent panel as built (nullptr: none, or moved)
    std::vector<size_t> targets;   // indices into `all` an assignment may reach
    std::vector<size_t> assigners; // Assigning or AssigningOwner indices
    std::vector<size_t> panels;    // FlexPanel indices (probe measures, gap edits, leaf hosts)
    std::vector<size_t> movable;   // leaves that may be taken out
    std::vector<size_t> flakies;
    PageHost* pages     = nullptr;
    size_t pageOccupant = SIZE_MAX;
    std::unique_ptr<Control> limbo;
    size_t limboIndex    = SIZE_MAX;
    bool scoped          = true;
    uint64_t assignments = 0u;
    size_t Add(Control* control, Panel* parent = nullptr)
    {
        all.push_back(control);
        dead.push_back(false);
        parentOf.push_back(parent);
        return all.size() - 1u;
    }
};
#pragma warning(pop)

void Assigning::Fire() const noexcept
{
    if (! armed || ! world)
        return;
    armed = false;
    ++fired;
    AssignTarget(*world, target, value);
}

HRESULT AssigningOwner::PrepareIntrinsicLayout(const MeasureContext& context) noexcept
{
    if (armed && world)
    {
        armed = false;
        ++fired;
        AssignTarget(*world, target, value);
    }
    const D2D1_RECT_F at = GetBounds();
    float y              = at.top;
    for (size_t index = 0u; index < GetLogicalChildCount(); ++index)
        if (Control* child = GetLogicalChild(index); child && child->IsVisible())
        {
            DesiredSize size;
            const HRESULT hr = child->Measure(context, LayoutConstraints::AtMost(at.right - at.left, std::nullopt), size);
            if (FAILED(hr))
                return hr;
            child->SetBounds(D2D1::RectF(at.left, y, at.right, y + size.sizeDip.height));
            y += size.sizeDip.height;
        }
    return S_OK;
}

void AssignTarget(World& world, size_t target, uint32_t value)
{
    if (target >= world.all.size() || world.dead[target])
        return;
    Control* control = world.all[target];
    ++world.assignments;
    const wchar_t* text = kTexts[value % kTexts.size()];
    if (auto* label = dynamic_cast<Label*>(control))
        label->SetText(text);
    else if (auto* button = dynamic_cast<Button*>(control))
        button->SetText(text);
    else if (auto* field = dynamic_cast<TextField*>(control))
        field->SetText(text);
    else if (auto* assigner = dynamic_cast<Assigning*>(control))
        assigner->SetSelf(1 + static_cast<int>(value % 3u));
    else if (auto* flex = dynamic_cast<FlexPanel*>(control))
        static_cast<void>(flex->SetGap(static_cast<float>(value % 7u)));
}

Control* AddLeaf(World& world, Panel& parent, uint32_t pick, uint32_t text, bool movable)
{
    Control* leaf = nullptr;
    switch (pick % 10u)
    {
        case 0u:
        case 1u: leaf = parent.AddChild<Label>(kTexts[text % kTexts.size()]); break;
        case 2u: leaf = parent.AddChild<Button>(kTexts[text % 3u]); break;
        case 3u: leaf = parent.AddChild<TextField>(kTexts[text % 3u]); break;
        case 4u: leaf = parent.AddChild<Assigning>(Hook::Content); break;
        case 5u: leaf = parent.AddChild<Assigning>(Hook::Size); break;
        case 6u: leaf = parent.AddChild<Assigning>(Hook::Measure); break;
        case 7u: leaf = parent.AddChild<Assigning>(Hook::Paint); break;
        case 8u: leaf = parent.AddChild<Flaky>(); break;
        default: leaf = parent.AddChild<Label>(kTexts[(text + 3u) % kTexts.size()]); break;
    }
    if (auto* label = dynamic_cast<Label*>(leaf); label && text % 2u)
        label->SetMultiline(true);
    const size_t index = world.Add(leaf, &parent);
    if (auto* assigner = dynamic_cast<Assigning*>(leaf))
    {
        assigner->world = &world;
        world.assigners.push_back(index);
    }
    if (dynamic_cast<Flaky*>(leaf))
        world.flakies.push_back(index);
    world.targets.push_back(index);
    if (movable)
        world.movable.push_back(index);
    return leaf;
}

struct Rng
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

void BuildFlexBranch(World& world, FlexPanel& panel, Rng& rng, int depth, Panel* parentPanel = nullptr)
{
    const size_t self = world.Add(&panel, parentPanel);
    world.panels.push_back(self);
    world.targets.push_back(self);
    static_cast<void>(panel.SetOrientation(rng.Below(2u) ? StackOrientation::Horizontal : StackOrientation::Vertical));
    static_cast<void>(panel.SetWrap(rng.Below(4u) == 0u));
    static_cast<void>(panel.SetGap(static_cast<float>(rng.Below(6u))));
    const uint32_t children = 1u + rng.Below(4u);
    for (uint32_t index = 0u; index < children; ++index)
    {
        const uint32_t kind = rng.Below(10u);
        if (depth < 3 && kind < 3u)
            BuildFlexBranch(world, *panel.AddChild<FlexPanel>(), rng, depth + 1, &panel);
        else if (depth < 3 && kind == 3u)
        {
            auto* owner     = panel.AddChild<AssigningOwner>();
            owner->world    = &world;
            const size_t at = world.Add(owner);
            world.assigners.push_back(at);
            RequireSucceeded(panel.SetChildOptions(owner, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(160.0f, 90.0f)}), "W6.3 twins owner size");
            for (uint32_t leaf = 0u, leaves = 1u + rng.Below(3u); leaf < leaves; ++leaf)
                AddLeaf(world, *owner, rng.Next(), rng.Next(), false);
        }
        else if (depth < 3 && kind == 4u)
        {
            auto* form = panel.AddChild<FormPanel>();
            static_cast<void>(world.Add(form));
            for (int field = 0; field < 2; ++field)
            {
                FormField* added = form->AddField(field ? L"b" : L"a", field ? L"Address" : L"Name");
                world.targets.push_back(world.Add(added->GetLabelControl()));
                auto* editor = added->AddEditor<TextField>(L"x");
                world.targets.push_back(world.Add(editor));
            }
        }
        else if (depth < 3 && kind == 5u)
        {
            auto* scroll = panel.AddChild<ScrollPanel>();
            static_cast<void>(world.Add(scroll));
            RequireSucceeded(panel.SetChildOptions(scroll, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(220.0f, 80.0f)}), "W6.3 twins scroll size");
            auto* content = scroll->AddChild<FlexPanel>();
            content->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 300.0f));
            BuildFlexBranch(world, *content, rng, depth + 1);
        }
        else
            AddLeaf(world, panel, rng.Next(), rng.Next(), true);
    }
}

void BuildWorld(World& world, uint64_t seed)
{
    Rng rng{seed * 0x9E3779B97F4A7C15ull + 1u};
    world.view       = std::make_unique<View>();
    const bool plain = rng.Below(3u) == 0u;
    if (plain)
    {
        // A plain Panel root: its FlexPanels are placed by the application, so no owner sits above both branches.
        auto root  = std::make_unique<Panel>();
        world.root = root.get();
        static_cast<void>(world.Add(world.root));
        auto* left  = root->AddChild<FlexPanel>();
        auto* right = root->AddChild<FlexPanel>();
        left->SetBounds(D2D1::RectF(0.0f, 0.0f, 390.0f, 600.0f));
        right->SetBounds(D2D1::RectF(400.0f, 0.0f, 800.0f, 600.0f));
        BuildFlexBranch(world, *left, rng, 1);
        BuildFlexBranch(world, *right, rng, 1);
        world.pages = right->AddChild<PageHost>();
        RequireSucceeded(right->SetChildOptions(world.pages, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(200.0f, 60.0f)}), "W6.3 twins pages");
        static_cast<void>(world.Add(world.pages));
        world.view->Host().SetRoot(std::move(root));
    }
    else
    {
        auto root  = std::make_unique<FlexPanel>();
        world.root = root.get();
        BuildFlexBranch(world, *root, rng, 0);
        world.pages = root->AddChild<PageHost>();
        RequireSucceeded(root->SetChildOptions(world.pages, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(200.0f, 60.0f)}), "W6.3 twins pages");
        static_cast<void>(world.Add(world.pages));
        world.view->Host().SetRoot(std::move(root));
    }
}

// One operation, identical in both worlds (indices into the same-shaped lists).
std::string ApplyOp(World& world, uint32_t kind, uint32_t a, uint32_t b, uint32_t c)
{
    const auto live = [&](const std::vector<size_t>& list, uint32_t pick) -> size_t
    {
        for (size_t step = 0u; step < list.size(); ++step)
        {
            const size_t index = list[(pick + step) % list.size()];
            if (! world.dead[index])
                return index;
        }
        return SIZE_MAX;
    };
    switch (kind)
    {
        case 0u:
        case 1u:
        {
            // Arm 1 to 3 assigners, each with a random target (any target, the assigner itself included).
            std::string names;
            for (uint32_t n = 0u, count = 1u + c % 3u; n < count; ++n)
            {
                const size_t at = live(world.assigners, a + n * 7u);
                if (at == SIZE_MAX)
                    break;
                const size_t target = (b + n * 13u) % 5u == 0u ? at : world.targets[(b + n * 31u) % world.targets.size()];
                if (auto* assigner = dynamic_cast<Assigning*>(world.all[at]))
                {
                    assigner->Arm(target, c + n);
                    names += std::format(" {}#{}->{}", HookName(assigner->hook), at, target);
                }
                else if (auto* owner = dynamic_cast<AssigningOwner*>(world.all[at]))
                {
                    owner->Arm(target, c + n);
                    names += std::format(" owner#{}->{}", at, target);
                }
            }
            return "arm" + names;
        }
        case 2u: AssignTarget(world, world.targets[a % world.targets.size()], b); return std::format("edit {}", world.targets[a % world.targets.size()]);
        case 3u:
        {
            const size_t at = 1u + a % (world.all.size() - 1u);
            if (! world.dead[at] && world.all[at] != world.root && at != world.limboIndex)
                world.all[at]->SetVisible(! world.all[at]->IsVisible());
            return std::format("visibility {}", at);
        }
        case 4u:
        {
            constexpr std::array<UINT, 5> widths{180u, 320u, 500u, 800u, 1100u};
            world.view->width = widths[c % widths.size()];
            return std::format("width {}", world.view->width);
        }
        case 5u:
        {
            const size_t at = live(world.panels, a);
            if (at == SIZE_MAX)
                return "measure none";
            constexpr std::array<float, 4> widths{140.0f, 230.0f, 300.0f, 650.0f};
            DesiredSize size;
            static_cast<void>(world.all[at]->Measure(MeasureContext{world.view->Host()}, LayoutConstraints::AtMost(widths[c % 4u], std::nullopt), size));
            return std::format("application measure {} at {}", at, widths[c % 4u]);
        }
        case 6u:
        {
            // A measurement fails for one preparation; the data comes back with an assignment.
            const size_t at = live(world.flakies, a);
            if (at == SIZE_MAX)
                return "fail none";
            auto* flaky = static_cast<Flaky*>(world.all[at]);
            flaky->fail = true;
            flaky->Touch();
            static_cast<void>(world.view->Settle(4));
            flaky->fail = false;
            flaky->Touch();
            return std::format("fail {}", at);
        }
        case 7u:
        {
            // Reparent: a leaf taken out of its FlexPanel (detached), or the detached one put into the PageHost.
            if (world.limbo)
            {
                const size_t was = world.pageOccupant;
                if (was != SIZE_MAX)
                    world.dead[was] = true;
                world.pageOccupant = world.limboIndex;
                world.pages->SetPage(std::move(world.limbo));
                world.limboIndex = SIZE_MAX;
                return std::format("to pages {}", world.pageOccupant);
            }
            const size_t at = live(world.movable, a);
            if (at == SIZE_MAX || at == world.pageOccupant)
                return "take none";
            Control* leaf = world.all[at];
            auto* parent  = dynamic_cast<FlexPanel*>(world.parentOf[at]);
            if (! parent)
                return "take none";
            const auto children = parent->GetChildren();
            for (size_t index = 0u; index < children.size(); ++index)
                if (children[index].get() == leaf)
                {
                    world.limbo        = parent->TakeChild(index);
                    world.limboIndex   = at;
                    world.parentOf[at] = nullptr;
                    static_cast<void>(parent->CompactChildren());
                    break;
                }
            return std::format("take {}", at);
        }
        case 8u:
        {
            const size_t at = live(world.panels, a);
            if (at == SIZE_MAX)
                return "options none";
            auto* panel = static_cast<FlexPanel*>(world.all[at]);
            if (auto* parent = dynamic_cast<FlexPanel*>(world.parentOf[at]))
            {
                FlexChildOptions options;
                switch (c % 4u)
                {
                    case 1u: options.constraints.minimumDip = D2D1::SizeF(static_cast<float>(40u + b % 160u), 0.0f); break;
                    case 2u: options.grow = 1.0f; break;
                    case 3u: options.explicitSizeDip = D2D1::SizeF(static_cast<float>(80u + b % 200u), static_cast<float>(30u + b % 60u)); break;
                    default: break;
                }
                static_cast<void>(parent->SetChildOptions(panel, options));
            }
            return std::format("options {}", at);
        }
        default:
        {
            // An edit and an armed assigner together.
            AssignTarget(world, world.targets[a % world.targets.size()], c);
            const size_t at = live(world.assigners, b);
            if (at != SIZE_MAX)
            {
                if (auto* assigner = dynamic_cast<Assigning*>(world.all[at]))
                    assigner->Arm(world.targets[c % world.targets.size()], b);
                else if (auto* owner = dynamic_cast<AssigningOwner*>(world.all[at]))
                    owner->Arm(world.targets[c % world.targets.size()], b);
            }
            return std::format("edit+arm {}", at);
        }
    }
}

void Disarm(World& world, uint64_t& unfired)
{
    for (const size_t at : world.assigners)
    {
        if (world.dead[at])
            continue;
        if (auto* assigner = dynamic_cast<Assigning*>(world.all[at]); assigner && assigner->armed)
        {
            ++unfired;
            assigner->armed = false;
        }
        else if (auto* owner = dynamic_cast<AssigningOwner*>(world.all[at]); owner && owner->armed)
        {
            ++unfired;
            owner->armed = false;
        }
    }
}

void Snapshot(World& world, std::vector<D2D1_RECT_F>& bounds, std::vector<float>& answers)
{
    for (size_t index = 0u; index < world.all.size(); ++index)
        bounds.push_back(world.dead[index] ? D2D1::RectF(-9.0f, -9.0f, -9.0f, -9.0f) : world.all[index]->GetBounds());
    for (const size_t at : world.panels)
    {
        if (world.dead[at])
            continue;
        for (const float width : {150.0f, 333.0f, 700.0f})
        {
            DesiredSize size;
            const HRESULT hr = world.all[at]->Measure(MeasureContext{world.view->Host()}, LayoutConstraints::AtMost(width, std::nullopt), size);
            answers.push_back(SUCCEEDED(hr) ? size.sizeDip.width : -1.0f);
            answers.push_back(SUCCEEDED(hr) ? size.sizeDip.height : -1.0f);
        }
    }
}

void TestRandomizedCallbackTwinsAgreeWithAFullRelayout()
{
    const uint64_t steps     = EnvNumber(L"DXUI_LAYOUT_TWINS_STEPS", 100u);
    const uint64_t seedCount = EnvNumber(L"DXUI_LAYOUT_TWINS_SEEDS", 3u);
    const uint64_t seedBase  = EnvNumber(L"DXUI_LAYOUT_TWINS_SEED", 0xD0C0001u);
    const bool verify        = EnvNumber(L"DXUI_LAYOUT_TWINS_VERIFY", 0u) != 0u;
    uint64_t failures        = 0u;
    uint64_t total           = 0u;
    uint64_t moreTurns       = 0u;
    uint64_t fewerTurns      = 0u;
    uint64_t neverIdleScoped = 0u;
    uint64_t neverIdleEager  = 0u;
    uint64_t firedDiffer     = 0u;
    uint64_t verifyMismatch  = 0u;
    uint64_t eagerStaleSteps = 0u;
    uint64_t printed         = 0u;
    std::map<int, uint64_t> turnDelta;
    const bool previousVerify = Detail::LayoutScopeVerificationEnabled();
    const auto restore        = wil::scope_exit([previousVerify] { static_cast<void>(Detail::SetLayoutScopeVerificationForTest(previousVerify)); });
    for (uint64_t s = 0u; s < seedCount; ++s)
    {
        const uint64_t seed = seedBase + s;
        World scopedWorld;
        World eagerWorld;
        eagerWorld.scoped  = false;
        const auto inWorld = [verify](World& world, auto&& body)
        {
            Detail::SetLayoutScopePruningForTest(world.scoped);
            static_cast<void>(Detail::SetLayoutScopeVerificationForTest(verify && world.scoped));
            body();
            Detail::SetLayoutScopePruningForTest(true);
            static_cast<void>(Detail::SetLayoutScopeVerificationForTest(false));
        };
        const auto build = [&](uint64_t from)
        {
            for (World* world : {&scopedWorld, &eagerWorld})
                inWorld(*world,
                        [&]
                {
                    world->limbo.reset();
                    world->view.reset();
                    const bool scoped = world->scoped;
                    *world            = World{};
                    world->scoped     = scoped;
                    BuildWorld(*world, from);
                    static_cast<void>(world->view->Settle());
                });
        };
        build(seed);
        Rng script{seed};
        uint64_t seedFailures = 0u;
        for (uint64_t step = 0u; step < steps; ++step)
        {
            const uint32_t count = 1u + script.Below(3u);
            std::array<std::array<uint32_t, 4>, 3> ops{};
            for (uint32_t n = 0u; n < count; ++n)
                ops[n] = {script.Below(10u), script.Next(), script.Next(), script.Next()};
            std::array<std::string, 2> names;
            std::array<int, 2> turns{};
            std::array<uint64_t, 2> unfired{};
            std::array<uint64_t, 2> fired{};
            std::array<std::vector<D2D1_RECT_F>, 2> bounds;
            std::array<std::vector<float>, 2> answers;
            uint64_t mismatches = 0u;
            for (World* world : {&scopedWorld, &eagerWorld})
                inWorld(*world,
                        [&]
                {
                    const size_t w = world->scoped ? 0u : 1u;
                    const Detail::WorkCounterScope scope;
                    for (const size_t at : world->assigners)
                    {
                        if (world->dead[at])
                            continue;
                        if (auto* assigner = dynamic_cast<Assigning*>(world->all[at]))
                            assigner->fired = 0u;
                        else if (auto* owner = dynamic_cast<AssigningOwner*>(world->all[at]))
                            owner->fired = 0u;
                    }
                    for (uint32_t n = 0u; n < count; ++n)
                    {
                        if (EnvNumber(L"DXUI_LAYOUT_TWINS_TRACE", 0u) > 1u)
                            Print(std::format("      op {} kind {} in {} world\n", n, ops[n][0], world->scoped ? "scoped" : "eager"));
                        const std::string applied = ApplyOp(*world, ops[n][0], ops[n][1], ops[n][2], ops[n][3]);
                        names[w] += (n ? " + " : "") + applied;
                        if (EnvNumber(L"DXUI_LAYOUT_TWINS_TRACE", 0u) > 1u)
                        {
                            std::string where;
                            if (const size_t at = world->targets[ops[n][1] % world->targets.size()]; at < world->all.size())
                                where = std::format(" (target {} {}{}{})",
                                                    at,
                                                    world->dead[at] ? "dead" : typeid(*world->all[at]).name(),
                                                    at == world->limboIndex ? " in limbo" : "",
                                                    at == world->pageOccupant ? " in the page" : "");
                            Print(std::format("      applied {}{}\n", applied, where));
                        }
                    }
                    turns[w] = world->view->Settle();
                    Disarm(*world, unfired[w]);
                    for (const size_t at : world->assigners)
                        if (! world->dead[at])
                        {
                            if (auto* assigner = dynamic_cast<Assigning*>(world->all[at]))
                                fired[w] += assigner->fired;
                            else if (auto* owner = dynamic_cast<AssigningOwner*>(world->all[at]))
                                fired[w] += owner->fired;
                        }
                    if (world->scoped)
                        mismatches = scope.Delta().layout.scopeVerifyMismatches;
                    Snapshot(*world, bounds[w], answers[w]);
                });
            ++total;
            if (EnvNumber(L"DXUI_LAYOUT_TWINS_TRACE", 0u) != 0u)
                Print(std::format("    [W6.3 twins] trace seed {:#x} step {}: turns {} (eager {}), fired {} (eager {}): {}\n",
                                  seed,
                                  step,
                                  turns[0],
                                  turns[1],
                                  fired[0],
                                  fired[1],
                                  names[0]));
            ++turnDelta[turns[0] - turns[1]];
            moreTurns += turns[0] > turns[1] ? 1u : 0u;
            fewerTurns += turns[0] < turns[1] ? 1u : 0u;
            neverIdleScoped += turns[0] == 16 ? 1u : 0u;
            neverIdleEager += turns[1] == 16 ? 1u : 0u;
            firedDiffer += fired[0] != fired[1] || unfired[0] != unfired[1] ? 1u : 0u;
            verifyMismatch += mismatches;
            size_t differ = bounds[0].size() == bounds[1].size() ? 0u : 1u;
            std::string detail;
            for (size_t index = 0u; index < (std::min)(bounds[0].size(), bounds[1].size()); ++index)
                if (! SameRect(bounds[0][index], bounds[1][index]))
                {
                    if (differ < 4u)
                        detail += std::format("      control {} {}: {} against eager {}\n",
                                              index,
                                              scopedWorld.dead[index] ? "dead" : typeid(*scopedWorld.all[index]).name(),
                                              Rect(bounds[0][index]),
                                              Rect(bounds[1][index]));
                    if (differ < 4u && ! scopedWorld.dead[index])
                        if (auto* ls = dynamic_cast<Label*>(scopedWorld.all[index]); ls && ! eagerWorld.dead[index])
                            if (auto* le = dynamic_cast<Label*>(eagerWorld.all[index]))
                            {
                                const auto narrow = [](std::wstring_view text)
                                {
                                    std::string out;
                                    for (const wchar_t c : text)
                                        out.push_back(c < 128 ? static_cast<char>(c) : '?');
                                    return out;
                                };
                                detail += std::format("        text \"{}\" against eager \"{}\"\n", narrow(ls->GetText()), narrow(le->GetText()));
                            }
                    ++differ;
                }
            const bool answersDiffer = answers[0] != answers[1];
            bool stepFails           = differ != 0u || answersDiffer || (turns[0] == 16 && turns[1] < 16) || mismatches != 0u;
            bool scopedWrong         = mismatches != 0u || (turns[0] == 16 && turns[1] < 16);
            std::string reference;
            if (stepFails)
            {
                // The reference: every control invalidated eagerly in both worlds, then settled again with pruning off, and the
                // snapshot taken again. A world whose bounds or answers before differ from its own reference was stale.
                std::array<std::vector<D2D1_RECT_F>, 2> freshBounds;
                std::array<std::vector<float>, 2> freshAnswers;
                for (World* world : {&scopedWorld, &eagerWorld})
                {
                    Detail::SetLayoutScopePruningForTest(false);
                    for (size_t index = 0u; index < world->all.size(); ++index)
                        if (! world->dead[index] && index != world->limboIndex)
                            Detail::InvalidateMeasureForTest(*world->all[index]);
                    static_cast<void>(world->view->Settle());
                    Snapshot(*world, freshBounds[world->scoped ? 0u : 1u], freshAnswers[world->scoped ? 0u : 1u]);
                    Detail::SetLayoutScopePruningForTest(true);
                }
                size_t scopedStale = freshAnswers[0] != answers[0] ? 1u : 0u;
                size_t eagerStale  = freshAnswers[1] != answers[1] ? 1u : 0u;
                for (size_t index = 0u; index < (std::min)(bounds[0].size(), freshBounds[0].size()); ++index)
                {
                    const bool sStale = ! SameRect(bounds[0][index], freshBounds[0][index]);
                    const bool e      = index < freshBounds[1].size() && ! SameRect(bounds[1][index], freshBounds[1][index]);
                    scopedStale += sStale ? 1u : 0u;
                    eagerStale += e ? 1u : 0u;
                    if ((sStale || e) && reference.size() < 2000u)
                        reference += std::format("      reference control {}: scoped {} relaid {}; eager {} relaid {}\n",
                                                 index,
                                                 Rect(bounds[0][index]),
                                                 Rect(freshBounds[0][index]),
                                                 Rect(bounds[1][index]),
                                                 Rect(freshBounds[1][index]));
                }
                scopedWrong = scopedWrong || scopedStale != 0u;
                eagerStaleSteps += eagerStale != 0u && scopedStale == 0u ? 1u : 0u;
                reference += std::format("      stale controls/answers: scoped {}, eager {}\n", scopedStale, eagerStale);
            }
            if (stepFails || turns[0] > turns[1])
            {
                if ((scopedWrong && seedFailures < 6u) || (! scopedWrong && printed < 12u))
                {
                    ++printed;
                    Print(std::format("    [W6.3 twins] seed {:#x} step {}: {} differ, answers {}, turns {} (eager {}), fired {}/{} unfired {}/{}, verify "
                                      "mismatches {}{} after {}\n{}{}",
                                      seed,
                                      step,
                                      differ,
                                      answersDiffer ? "DIFFER" : "agree",
                                      turns[0],
                                      turns[1],
                                      fired[0],
                                      fired[1],
                                      unfired[0],
                                      unfired[1],
                                      mismatches,
                                      scopedWrong ? " SCOPED WRONG" : (stepFails ? " (eager world stale)" : " (more turns)"),
                                      names[0],
                                      detail,
                                      reference));
                }
            }
            if (scopedWrong)
            {
                ++seedFailures;
                build(seed ^ (step + 1u) * 0x100000001ull);
            }
        }
        Print(std::format("    [W6.3 twins] seed {:#x}: {} steps, {} failing\n", seed, steps, seedFailures));
        failures += seedFailures;
        for (World* world : {&scopedWorld, &eagerWorld})
            inWorld(*world,
                    [&]
            {
                world->limbo.reset();
                world->view.reset();
            });
    }
    std::string deltas;
    for (const auto& [delta, n] : turnDelta)
        deltas += std::format(" {:+}:{}", delta, n);
    Print(std::format("    [W6.3 twins] callback twins: {} steps, {} failing; turns scoped-eager{}; more turns {}, fewer {}; never idle scoped {} eager {}; "
                      "callback counts differ in {} steps; verification mismatches {}; steps where only the eager world was stale {}\n",
                      total,
                      failures,
                      deltas,
                      moreTurns,
                      fewerTurns,
                      neverIdleScoped,
                      neverIdleEager,
                      firedDiffer,
                      verifyMismatch,
                      eagerStaleSteps));
    Require(failures == 0u, "W6.3: with assigning callbacks the scoped world lays out and measures like a full relayout");
    Require(moreTurns == 0u, "W6.3: with assigning callbacks the scoped world takes no more turns than the eager world");
}
} // namespace

void RunLayoutScopeCallbackTwinTests()
{
    DXUI_RUN_TEST(TestRandomizedCallbackTwinsAgreeWithAFullRelayout);
}
