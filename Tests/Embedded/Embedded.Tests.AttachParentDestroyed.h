#pragma once
// The application destroys a parent while a child attaches to it (Specs/Rendering/Rendering_EmbeddedD3D11.md, the borrowed
// preparation callback), on the embedded host, WARP. Included once from Embedded.Tests.Embedded.cpp; uses Check, Hr and
// StoppedTestClock from there. The Embedded suite runs it, and alone with --test-attach-parent-destroyed <name|all> (no window).
//
// An embedded host calls the application's requestPreparation at once from a direct call, and the application may destroy
// controls there. The control being attached is not yet among its parent's children, so it outlives the parent. What the tests
// prove is seen under the sanitizer: no use after free; the calls also have to return null.
#include <algorithm>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace AttachParentDestroyedTests
{
struct Scene;

// Panels of the application, each with children from its constructor: a subtree attached in one step.
struct Family final : public DxUi::Panel
{
    Family()
    {
        AddChild<DxUi::Button>(L"One");
        AddChild<DxUi::Label>(L"Two");
        AddChild<DxUi::TextField>();
    }
    Family(const Family&)            = delete;
    Family& operator=(const Family&) = delete;
    Family(Family&&)                 = delete;
    Family& operator=(Family&&)      = delete;
};
// Its first child runs application code when the inherited density changes, and destroys the parent of the whole subtree there.
struct DensityHook final : public DxUi::Panel
{
    explicit DensityHook(Scene& owner) : scene(owner)
    {
    }
    DensityHook(const DensityHook&)            = delete;
    DensityHook& operator=(const DensityHook&) = delete;
    DensityHook(DensityHook&&)                 = delete;
    DensityHook& operator=(DensityHook&&)      = delete;
    void OnDensityChanged() noexcept override;
    Scene& scene;
};
struct HookedFamily final : public DxUi::Panel
{
    explicit HookedFamily(Scene& owner)
    {
        AddChild<DensityHook>(owner);
        AddChild<DxUi::Label>(L"After the hook");
    }
    HookedFamily(const HookedFamily&)            = delete;
    HookedFamily& operator=(const HookedFamily&) = delete;
    HookedFamily(HookedFamily&&)                 = delete;
    HookedFamily& operator=(HookedFamily&&)      = delete;
};

// An embedded view whose root holds one branch; the branch holds (or is) the parent the child is attached to.
struct Scene
{
    static constexpr UINT kWidth  = 320u;
    static constexpr UINT kHeight = 200u;
    DxUi::EmbeddedHost view;
    DxUi::Panel* root = nullptr;
    size_t pass       = 0u; // the requests let through before the one that destroys the branch
    bool armed        = false;
    bool dropped      = false;
    bool preparing    = false;
    bool asked        = false;
    // Set: what the request does instead of dropping the branch; it may destroy the scene.
    std::function<void()> act;
    // Set: the branch is not destroyed but taken out of the view and kept here, or shown in `next`.
    bool keep   = false;
    Scene* next = nullptr;
    std::unique_ptr<DxUi::Control> kept;

    explicit Scene(GraphicsFixture& gpu)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "attach parent destroyed graphics");
        DxUi::EmbeddedCallbacks callbacks{};
        callbacks.requestPreparation = &Scene::Request;
        callbacks.context            = this;
        Hr(view.Attach(std::move(graphics), StoppedTestClock(callbacks)), "attach parent destroyed attach");
        // The lifetime cases advance page transitions and caret blinks on the fixture's clock.
        auto theme          = view.Controls().GetTheme();
        theme.reducedMotion = false;
        view.Controls().SetTheme(theme);
        auto owned = std::make_unique<DxUi::Panel>();
        root       = owned.get();
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
        view.Controls().SetRoot(std::move(owned));
    }
    Scene(const Scene&)            = delete;
    Scene& operator=(const Scene&) = delete;
    Scene(Scene&&)                 = delete;
    Scene& operator=(Scene&&)      = delete;
    ~Scene()
    {
        view.Controls().SetRoot({});
    }

    template <typename TControl> TControl* Branch()
    {
        auto* const branch = root->AddChild<TControl>();
        branch->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
        return branch;
    }
    // Prepares until nothing is asked, so the next request reaches the application.
    void Settle()
    {
        preparing = true;
        for (int turn = 0; turn < 8; ++turn)
        {
            asked = false;
            Hr(view.Prepare(kWidth, kHeight, 96.0f), "attach parent destroyed prepare");
            if (! asked)
                break;
        }
        preparing = false;
    }
    void Drop() noexcept
    {
        if (! std::exchange(armed, false))
            return;
        std::unique_ptr<DxUi::Control> taken = root->TakeChild(0u);
        dropped                              = taken != nullptr;
        if (next)
            next->Show(std::move(taken));
        else if (keep)
            kept = std::move(taken);
    }
    // The view shows `shown` instead of its root.
    void Show(std::unique_ptr<DxUi::Control> shown) noexcept
    {
        root = nullptr;
        view.Controls().SetRoot(std::move(shown));
    }
    static void Request(void* context) noexcept
    {
        auto& self = *static_cast<Scene*>(context);
        self.asked = true;
        if (! self.armed || self.preparing)
            return;
        if (self.pass == 0u && self.act)
        {
            self.armed = false;
            std::exchange(self.act, nullptr)();
            return;
        }
        if (self.pass == 0u)
        {
            self.Drop();
            return;
        }
        // The host tells the application once per preparation, so an attach reaches it once. To try each of the attach's later
        // requests too, the test prepares here, which the contract forbids an application to do.
        --self.pass;
        self.Settle();
    }
    void Finish()
    {
        static_cast<void>(root->CompactChildren());
        Settle();
    }
    // Runs `attach` with the application destroying the branch; returns whether it did. The view then goes on.
    bool Run(const std::function<bool()>& attach, bool& returnedNull)
    {
        Settle();
        armed        = true;
        returnedNull = attach();
        armed        = false;
        Finish();
        return dropped;
    }
};

inline void DensityHook::OnDensityChanged() noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    scene.Drop();
    if (! lifetime.expired())
        DxUi::Panel::OnDensityChanged();
}

// ---- 1. Every request of Panel::AddChild ------------------------------------------------------------------------------------
// The parent: a plain Panel below a plain Panel (no layout owner), a plain Panel in a FlexPanel, and a FlexPanel itself. The
// child: one that asks for no layout, one that does, a subtree. The first, the second, ... request of the attach destroys the
// parent, until an attach makes fewer.
template <typename TChild> size_t TryEveryRequest(GraphicsFixture& gpu, const char* what, std::string& failures)
{
    size_t total = 0u;
    for (const std::string_view parentKind : {"a Panel", "a Panel in a FlexPanel", "a FlexPanel"})
    {
        size_t request = 0u;
        for (; request < 16u; ++request)
        {
            std::cout << "attach, parent destroyed (" << what << " into " << parentKind << ", request " << request + 1u << "): " << std::flush;
            Scene scene(gpu);
            scene.pass          = request;
            DxUi::Panel* parent = nullptr;
            if (parentKind == "a Panel")
                parent = scene.Branch<DxUi::Panel>();
            else
            {
                parent = scene.Branch<DxUi::FlexPanel>();
                if (parentKind == "a Panel in a FlexPanel")
                    parent = parent->AddChild<DxUi::Panel>();
            }
            bool returnedNull    = false;
            const bool destroyed = scene.Run([&] { return parent->template AddChild<TChild>() == nullptr; }, returnedNull);
            std::cout << "destroyed " << destroyed << ", returned null " << returnedNull << '\n';
            if (destroyed != returnedNull)
                failures += std::string("\n  ") + what + " into " + std::string(parentKind) + ", request " + std::to_string(request + 1u);
            if (! destroyed)
                break;
        }
        if (request == 0u || request == 16u)
            failures += std::string("\n  ") + what + " into " + std::string(parentKind) + ": the attach made no request, or no end of them";
        total += request;
    }
    return total;
}

inline void TestAddChildLetsTheApplicationDestroyTheParent(GraphicsFixture& gpu)
{
    std::string failures;
    size_t total = 0u;
    total += TryEveryRequest<DxUi::Button>(gpu, "a Button", failures);
    total += TryEveryRequest<DxUi::Label>(gpu, "a Label", failures);
    total += TryEveryRequest<DxUi::FlexPanel>(gpu, "a FlexPanel", failures);
    total += TryEveryRequest<Family>(gpu, "a subtree", failures);
    std::cout << "attach, parent destroyed: " << total << " requests destroyed the parent\n";
    Check(failures.empty(), ("AddChild returns null, and only then, when the application destroys the parent inside one of its requests" + failures).c_str());
}

// ---- 2. Application code below the attached control --------------------------------------------------------------------------
// The attached subtree inherits another density; its first child's OnDensityChanged is application code and destroys the parent.
// The walk goes on to the second child, whose own ancestors end at the subtree.
inline void TestAttachedSubtreeCallbackDestroysTheParent(GraphicsFixture& gpu)
{
    Scene scene(gpu);
    auto* const parent = scene.Branch<DxUi::FlexPanel>();
    parent->SetDensity(DxUi::Density::Compact);
    scene.pass           = 100u; // the hook destroys the parent, no request does
    bool returnedNull    = false;
    const bool destroyed = scene.Run([&] { return parent->AddChild<HookedFamily>(scene) == nullptr; }, returnedNull);
    std::cout << "attach, parent destroyed by a child's density callback: destroyed " << destroyed << ", returned null " << returnedNull << '\n';
    Check(destroyed && returnedNull, "AddChild returns null when a callback below the attached control destroys the parent");
}

// ---- 3. The other ways to attach ---------------------------------------------------------------------------------------------
// Each with the application destroying the control that receives the child inside the call's first request.
inline void TestOtherAttachesLetTheApplicationDestroyTheParent(GraphicsFixture& gpu)
{
    const auto run = [&gpu](const char* what, auto attach)
    {
        std::cout << "attach, parent destroyed (" << what << "): " << std::flush;
        Scene scene(gpu);
        const std::function<bool()> call = attach(scene);
        bool returnedNull                = false;
        const bool destroyed             = scene.Run(call, returnedNull);
        std::cout << "destroyed " << destroyed << ", returned null " << returnedNull << '\n';
        Check(destroyed && returnedNull, what);
    };
    run("a TabControl's first tab", [](Scene& scene) -> std::function<bool()> {
        return [tabs = scene.Branch<DxUi::TabControl>()] { return tabs->AddTab<DxUi::Panel>(L"Tab") == nullptr; };
    });
    run("a TabControl's second tab",
        [](Scene& scene) -> std::function<bool()>
    {
        auto* const tabs = scene.Branch<DxUi::TabControl>();
        static_cast<void>(tabs->AddTab<Family>(L"First"));
        return [tabs] { return tabs->AddTab<Family>(L"Second") == nullptr; };
    });
    run("an Expander's content", [](Scene& scene) -> std::function<bool()> {
        return [expander = scene.Branch<DxUi::Expander>()] { return expander->SetContent<Family>() == nullptr; };
    });
    run("a FormField's editor", [](Scene& scene) -> std::function<bool()> {
        return [field = scene.Branch<DxUi::FormField>()] { return field->AddEditor<DxUi::TextField>() == nullptr; };
    });
    run("a FormPanel's field",
        [](Scene& scene) -> std::function<bool()> { return [form = scene.Branch<DxUi::FormPanel>()] { return form->AddField(L"id", L"Name") == nullptr; }; });
    // SetPage returns nothing; the page it was given goes with it.
    run("a PageHost's page",
        [](Scene& scene) -> std::function<bool()>
    {
        return [pages = scene.Branch<DxUi::PageHost>()]
        {
            pages->SetPage(std::make_unique<Family>());
            return true;
        };
    });
}

// ---- 4. The parent taken out of its host, and kept --------------------------------------------------------------------------
// The control being attached is not yet among its parent's children, so the walk that takes the parent out of the host does not
// reach it. It has to end on the host its parent stands on: the host the parent left can be destroyed at any time.
struct Seen final : public DxUi::Panel
{
    Seen()
    {
        AddChild<DxUi::Button>(L"One");
        AddChild<DxUi::Label>(L"Two");
    }
    Seen(const Seen&)            = delete;
    Seen& operator=(const Seen&) = delete;
    Seen(Seen&&)                 = delete;
    Seen& operator=(Seen&&)      = delete;
    // The whole subtree: a child left on the host its parent has left points to it when it is destroyed.
    [[nodiscard]] bool StandsOn(const DxUi::ControlHost* host) const noexcept
    {
        return GetHost() == host && std::all_of(GetChildren().begin(), GetChildren().end(), [host](const std::unique_ptr<DxUi::Control>& child) {
            return DxUi::AssignAccess::Host(*child) == host;
        });
    }
};

// Each request of `attach` in turn takes the branch out of its view, which is then destroyed; the branch goes on in another
// view: `other` during the request, or a later one. `attach` returns the attached control.
template <typename TParent> void TryTakenOut(GraphicsFixture& gpu, const char* what, bool toOther, const std::function<Seen*(TParent&)>& attach)
{
    std::string failures;
    size_t request = 0u;
    for (; request < 16u; ++request)
    {
        std::cout << "attach, parent taken out (" << what << ", request " << request + 1u << "): " << std::flush;
        Scene other(gpu);
        auto scene     = std::make_unique<Scene>(gpu);
        scene->pass    = request;
        scene->keep    = true;
        scene->next    = toOther ? &other : nullptr;
        auto& parent   = *scene->Branch<TParent>();
        Seen* attached = nullptr;
        bool present   = false;
        const bool out = scene->Run(
            [&]
        {
            attached = attach(parent);
            return attached != nullptr;
        },
            present);
        const DxUi::ControlHost* const expected = ! out ? &scene->view.Controls() : toOther ? &other.view.Controls() : nullptr;
        const bool follows                      = present && attached->StandsOn(expected);
        std::cout << "taken out " << out << ", attached " << present << ", on its parent's host " << follows << std::endl;
        if (! follows)
            failures += std::string("\n  ") + what + ", request " + std::to_string(request + 1u);
        if (! out)
            break;
        std::unique_ptr<DxUi::Control> kept = std::move(scene->kept);
        scene.reset(); // the host the parent left
        if (kept)
            other.Show(std::move(kept));
        other.Settle();
        if (present && ! attached->StandsOn(&other.view.Controls()))
            failures += std::string("\n  ") + what + ", request " + std::to_string(request + 1u) + ": not on the later host";
    }
    Check(request != 0u && request != 16u, "the attach makes requests, and an end of them");
    Check(failures.empty(), ("a control attached to a parent taken out of its host stands on its parent's host" + failures).c_str());
}

[[nodiscard]] inline Seen* AttachPage(DxUi::PageHost& pages)
{
    pages.SetPage(std::make_unique<Seen>());
    return static_cast<Seen*>(pages.GetPage());
}

inline void TestAttachFollowsAParentTakenOutOfItsHost(GraphicsFixture& gpu)
{
    TryTakenOut<DxUi::Panel>(gpu, "a Panel", false, [](DxUi::Panel& parent) { return parent.AddChild<Seen>(); });
    TryTakenOut<DxUi::FlexPanel>(gpu, "a FlexPanel", false, [](DxUi::FlexPanel& parent) { return parent.AddChild<Seen>(); });
}
inline void TestPageAttachFollowsAPageHostTakenOutOfItsHost(GraphicsFixture& gpu)
{
    TryTakenOut<DxUi::PageHost>(gpu, "a PageHost", false, &AttachPage);
}
inline void TestAttachFollowsAParentToAnotherHost(GraphicsFixture& gpu)
{
    TryTakenOut<DxUi::Panel>(gpu, "a Panel, to another view", true, [](DxUi::Panel& parent) { return parent.AddChild<Seen>(); });
    TryTakenOut<DxUi::PageHost>(gpu, "a PageHost, to another view", true, &AttachPage);
}

// Application code when it leaves a host.
struct LeaveHook final : public DxUi::Control
{
    explicit LeaveHook(std::function<void()> action) : onLeave(std::move(action))
    {
    }
    LeaveHook(const LeaveHook&)            = delete;
    LeaveHook& operator=(const LeaveHook&) = delete;
    LeaveHook(LeaveHook&&)                 = delete;
    LeaveHook& operator=(LeaveHook&&)      = delete;
    void Paint(DxUi::ControlHost&) const override
    {
    }
    void PropagateHost(DxUi::ControlHost* host) noexcept override
    {
        const bool leaves = GetHost() && ! host; // a control attached to a parent without a host leaves none
        DxUi::Control::PropagateHost(host);
        if (leaves && onLeave)
            std::exchange(onLeave, {})();
    }
    std::function<void()> onLeave;
};
// A panel whose first child is a LeaveHook; the walk goes on to the second.
struct LeavingFamily final : public DxUi::Panel
{
    explicit LeavingFamily(std::function<void()> action)
    {
        AddChild<LeaveHook>(std::move(action));
        AddChild<DxUi::Label>(L"After the hook");
    }
    LeavingFamily(const LeavingFamily&)            = delete;
    LeavingFamily& operator=(const LeavingFamily&) = delete;
    LeavingFamily(LeavingFamily&&)                 = delete;
    LeavingFamily& operator=(LeavingFamily&&)      = delete;
};

// The walk that takes the control off the host its parent left runs application code too, which destroys the kept parent.
inline void TestFollowingAParentLetsTheApplicationDestroyIt(GraphicsFixture& gpu)
{
    Scene scene(gpu);
    scene.keep           = true;
    auto* const parent   = scene.Branch<DxUi::FlexPanel>();
    bool returnedNull    = false;
    const bool destroyed = scene.Run([&] { return parent->AddChild<LeavingFamily>([&scene] { scene.kept.reset(); }) == nullptr; }, returnedNull);
    std::cout << "attach, parent taken out then destroyed: taken out " << destroyed << ", destroyed " << (scene.kept == nullptr) << ", returned null "
              << returnedNull << '\n';
    Check(destroyed && ! scene.kept && returnedNull, "AddChild returns null when leaving its parent's former host destroys the parent");
}

// ---- 5. The calls that go on with AddChild's result --------------------------------------------------------------------------
// Each request of the call in turn destroys the control. `call` returns whether it returned null.
template <typename TParent> void TryCall(GraphicsFixture& gpu, const char* what, const std::function<bool(TParent&)>& call)
{
    std::string failures;
    size_t request = 0u;
    for (; request < 16u; ++request)
    {
        std::cout << "attach, parent destroyed (" << what << ", request " << request + 1u << "): " << std::flush;
        Scene scene(gpu);
        scene.pass           = request;
        auto& parent         = *scene.Branch<TParent>();
        bool returnedNull    = false;
        const bool destroyed = scene.Run([&] { return call(parent); }, returnedNull);
        std::cout << "destroyed " << destroyed << ", returned null " << returnedNull << std::endl;
        if (destroyed != returnedNull)
            failures += "\n  request " + std::to_string(request + 1u);
        if (! destroyed)
            break;
    }
    Check(request != 0u && request != 16u, "the call makes requests, and an end of them");
    Check(failures.empty(), (std::string(what) + " returns null, and only then, when one of its requests destroys the control" + failures).c_str());
}

inline void TestRadioButtonsAddItemReturnsNull(GraphicsFixture& gpu)
{
    TryCall<DxUi::RadioButtons>(gpu, "RadioButtons::AddItem", [](DxUi::RadioButtons& group) { return group.AddItem(L"Item") == nullptr; });
}
inline void TestToolbarAddButtonReturnsNull(GraphicsFixture& gpu)
{
    TryCall<DxUi::Toolbar>(gpu, "Toolbar::AddButton", [](DxUi::Toolbar& bar) { return bar.AddButton(L"Tip", L"\xE710") == nullptr; });
}
inline void TestToolbarAddToggleButtonReturnsNull(GraphicsFixture& gpu)
{
    TryCall<DxUi::Toolbar>(gpu, "Toolbar::AddToggleButton", [](DxUi::Toolbar& bar) { return bar.AddToggleButton(L"Tip", L"\xE710") == nullptr; });
}
// It returns nothing: only its return is proven.
inline void TestToolbarAddSeparatorReturns(GraphicsFixture& gpu)
{
    Scene scene(gpu);
    auto* const bar      = scene.Branch<DxUi::Toolbar>();
    bool returned        = false;
    const bool destroyed = scene.Run(
        [bar]
    {
        bar->AddSeparator();
        return true;
    },
        returned);
    Check(destroyed && returned, "Toolbar::AddSeparator returns when its request destroys the toolbar");
}

// The Expander arranges the content it was given; the content's OnBoundsChanged is application code.
struct BoundsHook final : public DxUi::Panel
{
    explicit BoundsHook(Scene& owner) : scene(owner)
    {
    }
    BoundsHook(const BoundsHook&)            = delete;
    BoundsHook& operator=(const BoundsHook&) = delete;
    BoundsHook(BoundsHook&&)                 = delete;
    BoundsHook& operator=(BoundsHook&&)      = delete;
    void OnBoundsChanged() noexcept override
    {
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        scene.Drop();
        if (! lifetime.expired())
            DxUi::Panel::OnBoundsChanged();
    }
    Scene& scene;
};
inline void TestExpanderContentDestroyedByItsArrange(GraphicsFixture& gpu)
{
    Scene scene(gpu);
    auto* const expander = scene.Branch<DxUi::Expander>();
    scene.pass           = 100u; // the content destroys the Expander, no request does
    bool returnedNull    = false;
    const bool destroyed = scene.Run([&] { return expander->SetContent<BoundsHook>(scene) == nullptr; }, returnedNull);
    std::cout << "an Expander's content destroys it when arranged: destroyed " << destroyed << ", returned null " << returnedNull << '\n';
    Check(destroyed && returnedNull, "SetContent returns null when arranging the content destroys the Expander");
}

// ---- 6. A page that leaves destroys its PageHost ------------------------------------------------------------------------------
// The page that leaves is no longer among the PageHost's own and outlives it; its walk goes on to the hook's sibling. What is
// proven is seen under the sanitizer.
inline void AdvanceView(Scene& scene, uint64_t& now, uint64_t byMs)
{
    scene.preparing = true; // a request made by the advance is not answered inside it
    static_cast<void>(scene.view.AdvanceAnimation(now += byMs));
    scene.Settle();
}
inline void TestLandedPageDestroysThePageHost(GraphicsFixture& gpu)
{
    Scene scene(gpu);
    auto* const pages = scene.Branch<DxUi::PageHost>();
    pages->SetPage(std::make_unique<LeavingFamily>([&scene] { scene.Drop(); }));
    scene.Settle();
    pages->SetPage(std::make_unique<Family>());
    scene.Settle();
    Check(pages->HasActiveTransition(), "the page change is a transition");
    scene.pass   = 100u; // the page that leaves destroys the PageHost, no request does
    scene.armed  = true;
    uint64_t now = 1'000u;
    for (int turn = 0; turn < 8 && ! scene.dropped; ++turn)
        AdvanceView(scene, now, turn == 0 ? 0u : 2'000u);
    Check(scene.dropped, "the page that left destroyed the PageHost when the transition landed");
    scene.Finish();
}
inline void TestRetiredPageDestroysThePageHost(GraphicsFixture& gpu)
{
#if DXUI_ENABLE_DIAGNOSTICS
    // Pages over the snapshot budget: the page that leaves is drawn live, and a second page change keeps it for its composite.
    DxUi::Detail::SetPageSnapshotBudgetForTest(320ull * 200ull);
    const auto restore = wil::scope_exit([]() noexcept { DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt); });
    Scene scene(gpu);
    auto* const pages = scene.Branch<DxUi::PageHost>();
    pages->SetPage(std::make_unique<LeavingFamily>([&scene] { scene.Drop(); }));
    scene.Settle();
    uint64_t now = 1'000u;
    pages->SetPage(std::make_unique<Family>());
    scene.Settle();
    AdvanceView(scene, now, 0u);
    AdvanceView(scene, now, 16u);
    scene.pass  = 100u;
    scene.armed = true;
    pages->SetPage(std::make_unique<Family>());
    Check(! scene.dropped && pages->HasActiveTransition(), "the interrupted transition keeps the page that left");
    scene.Settle();
    AdvanceView(scene, now, 16u);
    Check(scene.dropped, "the page that was kept destroyed the PageHost at the frame after its composite");
    scene.Finish();
#else
    static_cast<void>(gpu);
#endif
}

// ---- 7. A panel that is being cleared -----------------------------------------------------------------------------------------
// ClearChildren holds the children while they leave. The first one's leaving adds a subtree to the second; a callback in that
// subtree destroys the cleared panel, and the subtree's walk goes on to its next child.
struct JoinHook final : public DxUi::Control
{
    explicit JoinHook(Scene& owner) : scene(owner)
    {
    }
    JoinHook(const JoinHook&)            = delete;
    JoinHook& operator=(const JoinHook&) = delete;
    JoinHook(JoinHook&&)                 = delete;
    JoinHook& operator=(JoinHook&&)      = delete;
    void Paint(DxUi::ControlHost&) const override
    {
    }
    void PropagateHost(DxUi::ControlHost* host) noexcept override
    {
        DxUi::Control::PropagateHost(host);
        if (host)
            scene.Drop();
    }
    Scene& scene;
};
struct JoiningFamily final : public DxUi::Panel
{
    explicit JoiningFamily(Scene& owner)
    {
        AddChild<JoinHook>(owner);
        AddChild<DxUi::Label>(L"After the hook");
    }
    JoiningFamily(const JoiningFamily&)            = delete;
    JoiningFamily& operator=(const JoiningFamily&) = delete;
    JoiningFamily(JoiningFamily&&)                 = delete;
    JoiningFamily& operator=(JoiningFamily&&)      = delete;
};
inline void TestClearedPanelDestroyedBelowASibling(GraphicsFixture& gpu)
{
    Scene scene(gpu);
    auto* const cleared  = scene.Branch<DxUi::Panel>();
    DxUi::Panel* sibling = nullptr;
    static_cast<void>(cleared->AddChild<LeaveHook>([&] { static_cast<void>(sibling->AddChild<JoiningFamily>(scene)); }));
    sibling              = cleared->AddChild<DxUi::Panel>();
    scene.pass           = 100u;
    bool returned        = false;
    const bool destroyed = scene.Run(
        [cleared]
    {
        cleared->ClearChildren();
        return true;
    },
        returned);
    Check(destroyed && returned, "ClearChildren returns when a callback below one of its children destroys the panel");
}

// ---- 5. A panel that moves while its host change is walking its children ------------------------------------------------------
// A child that runs the application's code after it joined a host or left one, once each.
struct WalkHook final : public DxUi::Control
{
    WalkHook()                           = default;
    WalkHook(const WalkHook&)            = delete;
    WalkHook& operator=(const WalkHook&) = delete;
    WalkHook(WalkHook&&)                 = delete;
    WalkHook& operator=(WalkHook&&)      = delete;
    void Paint(DxUi::ControlHost&) const override
    {
    }
    void PropagateHost(DxUi::ControlHost* host) noexcept override
    {
        const DxUi::ControlHost* const before = GetHost();
        DxUi::Control::PropagateHost(host);
        if (GetHost() == before)
            return;
        if (const auto run = std::exchange(host ? onJoin : onLeave, nullptr))
            run();
    }
    std::function<void()> onJoin;
    std::function<void()> onLeave;
};
// Three children: the one that acts is the first, the second or the last.
struct WalkedPanel final : public DxUi::Panel
{
    explicit WalkedPanel(size_t place)
    {
        for (size_t index = 0u; index < 3u; ++index)
        {
            if (index == place)
                hook = AddChild<WalkHook>();
            else
                AddChild<DxUi::Label>(L"Beside the hook");
        }
    }
    WalkedPanel(const WalkedPanel&)            = delete;
    WalkedPanel& operator=(const WalkedPanel&) = delete;
    WalkedPanel(WalkedPanel&&)                 = delete;
    WalkedPanel& operator=(WalkedPanel&&)      = delete;
    WalkHook* hook                             = nullptr;
};
[[nodiscard]] inline bool StandsWholeOn(const DxUi::Control& control, const DxUi::ControlHost* host)
{
    const auto* const panel = dynamic_cast<const DxUi::Panel*>(&control);
    return DxUi::AssignAccess::Host(control) == host &&
           (! panel || std::ranges::all_of(panel->GetChildren(), [host](const auto& child) { return StandsWholeOn(*child, host); }));
}

enum class PanelMove : uint8_t
{
    LeavesAndIsPutBack, // the child acts as it leaves: the panel is shown again on the host
    JoinsAndIsTakenOut, // the child acts as it joins: the panel is taken out for good
    JoinsAndIsPutBack,  // the child acts as it joins: the panel is taken out and shown again on the host
};
// The panel is a branch of a tree that leaves or joins the host. Wherever the child that acts stands, the panel ends whole: every
// child is on the panel's own host.
inline void TestPanelMovesInItsOwnWalk(GraphicsFixture& gpu, PanelMove move)
{
    std::string failures;
    for (size_t place = 0u; place < 3u; ++place)
    {
        Scene scene(gpu);
        DxUi::ControlHost& host = scene.view.Controls();
        auto tree               = std::make_unique<DxUi::Panel>();
        DxUi::Panel* const top  = tree.get();
        auto* const walked      = top->AddChild<WalkedPanel>(place);
        std::unique_ptr<DxUi::Control> taken;
        size_t runs    = 0u;
        const auto act = [&]
        {
            ++runs;
            taken = top->TakeChild(0u);
            if (move != PanelMove::JoinsAndIsTakenOut)
                scene.Show(std::move(taken));
        };
        if (move == PanelMove::LeavesAndIsPutBack)
        {
            scene.Show(std::move(tree));
            walked->hook->onLeave = act;
            scene.Show(std::make_unique<DxUi::Panel>()); // the tree leaves the host
        }
        else
        {
            walked->hook->onJoin = act;
            scene.Show(std::move(tree));
        }
        const DxUi::ControlHost* const expected = move == PanelMove::JoinsAndIsTakenOut ? nullptr : &host;
        if (runs != 1u || ! StandsWholeOn(*walked, expected))
            failures += " " + std::to_string(place);
    }
    Check(failures.empty(), ("a panel that moves in its own walk ends with every child on its host; the acting child's place:" + failures).c_str());
}

// A child destroys the host as it joins it, or as it leaves it, while its siblings are still to be walked: none is left on that host.
inline void TestPanelChildDestroysTheHost(GraphicsFixture& gpu, bool joins)
{
    for (size_t place = 0u; place < 3u; ++place)
    {
        auto scene = std::make_unique<Scene>(gpu);
        if (joins)
        {
            // The panel is not yet among its parent's children: the host that goes does not find it in its tree.
            struct Joining final : public DxUi::Panel
            {
                Joining(size_t at, std::function<void()> action)
                {
                    AddChild<WalkedPanel>(at)->hook->onJoin = std::move(action);
                }
                Joining(const Joining&)            = delete;
                Joining& operator=(const Joining&) = delete;
                Joining(Joining&&)                 = delete;
                Joining& operator=(Joining&&)      = delete;
            };
            auto* const parent = scene->Branch<DxUi::Panel>();
            Check(parent->AddChild<Joining>(place, [&scene] { scene.reset(); }) == nullptr && ! scene,
                  "AddChild returns null when a child of what it attaches destroys the host");
            continue;
        }
        auto* const walked    = scene->root->AddChild<WalkedPanel>(place);
        walked->hook->onLeave = [&scene] { scene.reset(); };
        const auto taken      = scene->root->TakeChild(0u);
        Check(taken.get() == walked && ! scene && StandsWholeOn(*walked, nullptr), "a panel whose child destroys the host it leaves is whole on no host");
    }
}

// A panel left one host and is on its way to another view, or out of another view, when a request of that later change destroys the
// host it left first, whose own change is still on the stack: the later change goes on, with every child.
inline void TestLaterMoveOutlivesTheHostLeftFirst(GraphicsFixture& gpu, bool takenOut)
{
    std::string failures;
    for (size_t place = 0u; place < 3u; ++place)
    {
        size_t request = 0u;
        for (; request < 16u; ++request)
        {
            Scene other(gpu);
            auto left          = std::make_unique<Scene>(gpu);
            auto* const middle = left->root->AddChild<DxUi::Panel>();
            auto* const holder = middle->AddChild<DxUi::Panel>();
            auto* const walked = holder->AddChild<WalkedPanel>(place);
            std::unique_ptr<DxUi::Control> panel;
            walked->hook->onLeave = [&]
            {
                std::unique_ptr<DxUi::Control> shown = middle->TakeChild(0u);
                if (takenOut)
                    other.Show(std::move(shown));
                other.Settle();
                other.act   = [&left] { left.reset(); };
                other.pass  = request;
                other.armed = true;
                if (takenOut)
                    panel = holder->TakeChild(0u);
                else
                    other.Show(std::move(shown));
            };
            const std::unique_ptr<DxUi::Control> taken = left->root->TakeChild(0u);
            other.armed                                = false;
            other.act                                  = nullptr;
            if (left)
                break;
            const DxUi::ControlHost* const expected = takenOut ? nullptr : &other.view.Controls();
            if (! StandsWholeOn(*walked, expected) || (takenOut ? panel.get() != walked : other.view.Controls().GetRoot() != holder))
                failures += " " + std::to_string(place) + "/" + std::to_string(request + 1u);
        }
        Check(request > 0u && request < 16u, "the later change makes a request, and an end of them");
    }
    Check(failures.empty(), ("a later change of host ends where it was asked; the acting child's place and the request:" + failures).c_str());
}

// ClearChildren holds the children out of the tree while they leave: the host destroyed by one of them, or by a request the call makes
// before the first of them leaves, is read by none of the others, and each of them is told once that it left.
inline void TestClearChildrenDestroysTheHost(GraphicsFixture& gpu)
{
    for (size_t place = 0u; place < 3u; ++place)
    {
        auto scene          = std::make_unique<Scene>(gpu);
        auto* const cleared = scene->Branch<DxUi::Panel>();
        size_t gone         = 0u;
        for (size_t index = 0u; index < 3u; ++index)
            cleared->AddChild<WalkHook>()->onLeave = [&scene, &gone, acts = index == place]
            {
                ++gone;
                if (acts)
                    scene.reset();
            };
        cleared->ClearChildren();
        Check(! scene && gone == 3u, "every child of a cleared panel leaves a host that one of them destroys");
    }
}
inline void TestRequestOfClearChildrenDestroysTheHost(GraphicsFixture& gpu)
{
    size_t request = 0u;
    for (; request < 16u; ++request)
    {
        auto scene          = std::make_unique<Scene>(gpu);
        auto* const cleared = scene->Branch<DxUi::Panel>();
        size_t gone         = 0u;
        for (size_t index = 0u; index < 3u; ++index)
            cleared->AddChild<WalkHook>()->onLeave = [&gone] { ++gone; };
        scene->Settle();
        scene->act   = [&scene] { scene.reset(); };
        scene->pass  = request;
        scene->armed = true;
        cleared->ClearChildren();
        Check(gone == 3u, "every child of a cleared panel leaves a host that a request destroys");
        if (! scene)
            continue;
        scene->armed = false;
        scene->act   = nullptr;
        break;
    }
    std::cout << "attach, the host destroyed by a request of ClearChildren: " << request << " requests\n";
    Check(request > 0u && request < 16u, "ClearChildren makes a request, and an end of them");
}

// An application panel that stays on `instead` when it is told to be on no host, and that the application moves from host to host.
struct MovedPanel final : public DxUi::Panel
{
    MovedPanel()                             = default;
    MovedPanel(const MovedPanel&)            = delete;
    MovedPanel& operator=(const MovedPanel&) = delete;
    MovedPanel(MovedPanel&&)                 = delete;
    MovedPanel& operator=(MovedPanel&&)      = delete;
    void PropagateHost(DxUi::ControlHost* host) noexcept override
    {
        DxUi::Panel::PropagateHost(host ? host : instead);
    }
    DxUi::ControlHost* instead = nullptr;
};
// A PageHost whose transition still holds the page a retarget kept goes to another host, straight or put there by a child of its page
// as the page leaves: the transition has ended there, and nothing of it reads the first host, which is destroyed next.
inline void TestTransitionEndsWhenThePageHostChangesHost(GraphicsFixture& gpu, bool byItsPage)
{
    DxUi::Detail::SetPageSnapshotBudgetForTest(1000u); // the page that leaves is painted live, so a retarget keeps it
    const auto budget = wil::scope_exit([]() noexcept { DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt); });
    Scene other(gpu);
    DxUi::ControlHost* const joined = &other.view.Controls();
    auto scene                      = std::make_unique<Scene>(gpu);
    auto* const moved               = scene->Branch<MovedPanel>();
    auto* const pages               = moved->AddChild<DxUi::PageHost>();
    pages->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    pages->SetPage(std::make_unique<Family>());
    const std::weak_ptr<int> retired = DxUi::GetControlLifetimeToken(*pages->GetPage());
    scene->Settle();
    pages->SetPage(std::make_unique<Family>());
    const std::weak_ptr<int> leaving = DxUi::GetControlLifetimeToken(*pages->GetPage());
    scene->Settle();
    auto last          = std::make_unique<WalkedPanel>(0u);
    auto* const walked = last.get();
    pages->SetPage(std::move(last));
    scene->Settle();
    Check(pages->HasActiveTransition() && ! retired.expired() && ! leaving.expired(), "a PageHost that changes host holds the page a retarget kept");
    const auto endedThere = [&]
    {
        Check(DxUi::AssignAccess::Host(*pages) == joined && StandsWholeOn(*walked, joined), "a PageHost that changes host has its page whole there");
        Check(! pages->HasActiveTransition() && retired.expired() && leaving.expired() && DxUi::PageTransitionAccess::SnapshotBytes(*pages) == 0u &&
                  ! DxUi::PageTransitionAccess::HoldsContext(*pages),
              "a PageHost that changes host has ended its transition");
    };
    if (byItsPage)
        walked->hook->onLeave = [&]
        {
            moved->PropagateHost(joined);
            scene.reset();
            endedThere();
        };
    else
        moved->instead = joined;
    const std::unique_ptr<DxUi::Control> taken = scene->root->TakeChild(0u);
    if (! byItsPage)
    {
        scene.reset();
        endedThere();
    }
    moved->instead = nullptr;
    moved->PropagateHost(nullptr);
    Check(taken.get() == moved && ! scene && StandsWholeOn(*walked, nullptr), "a PageHost that changed host leaves the next one whole");
}

// The Expander reaches the children its panel's walk does not visit: it stops there for the same reason.
inline void TestExpanderMovesInItsOwnWalk(GraphicsFixture& gpu)
{
    Scene scene(gpu);
    auto tree              = std::make_unique<DxUi::Panel>();
    DxUi::Panel* const top = tree.get();
    auto* const expander   = top->AddChild<DxUi::Expander>();
    DxUi::Panel& children  = *expander;
    auto* const hook       = children.AddChild<WalkHook>();
    static_cast<void>(children.AddChild<DxUi::Label>(L"After the hook"));
    std::unique_ptr<DxUi::Control> taken;
    hook->onJoin = [&] { taken = top->TakeChild(0u); };
    scene.Show(std::move(tree));
    Check(taken.get() == expander && StandsWholeOn(*expander, nullptr), "an Expander taken out by a child it reaches itself leaves no child on the host");
}

// ---- 6. The host that is joined or left goes in one of its own requests -------------------------------------------------------
enum class HostRequest : uint8_t
{
    AddChild,  // to a panel of the host's tree, which goes with it
    TakeChild, // from a panel of the host's tree
    SetPage,   // of a PageHost the application takes out first
};
// The first, the second, ... request of the call destroys the host, until a call makes fewer: a control that is joining the host, or
// leaving it, reads it no more (seen under the sanitizer), and what outlives the host is on none.
inline void TestRequestDestroysTheHost(GraphicsFixture& gpu, HostRequest call)
{
    size_t request = 0u;
    for (; request < 16u; ++request)
    {
        auto scene             = std::make_unique<Scene>(gpu);
        auto* const branch     = scene->Branch<DxUi::PageHost>();
        DxUi::Panel* const top = scene->root;
        auto* const family     = top->AddChild<Family>();
        branch->SetPage(std::make_unique<Family>());
        for (int turn = 0; turn < 64 && branch->HasActiveTransition(); ++turn)
            static_cast<void>(branch->Tick(scene->view.Controls(), scene->view.Controls().GetAnimationTickMs() + 1000u * static_cast<uint64_t>(turn + 1)));
        std::unique_ptr<DxUi::Control> taken;
        scene->Settle();
        scene->act = [&]
        {
            if (call == HostRequest::SetPage)
                taken = top->TakeChild(0u);
            scene.reset();
        };
        scene->pass  = request;
        scene->armed = true;
        switch (call)
        {
            case HostRequest::AddChild:
                Check((top->AddChild<Family>() == nullptr) == ! scene, "AddChild returns null when its host goes with its panel");
                break;
            case HostRequest::TakeChild: taken = top->TakeChild(1u); break;
            case HostRequest::SetPage: branch->SetPage(std::make_unique<Family>()); break;
        }
        if (scene)
        {
            scene->armed = false;
            scene->act   = nullptr;
            break;
        }
        Check(! taken || StandsWholeOn(*taken, nullptr), "what outlives a host destroyed in its own request is on no host");
        Check(call != HostRequest::TakeChild || ! taken || taken.get() == family, "TakeChild gives the child it took");
        if (call == HostRequest::SetPage)
            Check(taken.get() == branch && (! branch->GetPage() || StandsWholeOn(*branch->GetPage(), nullptr)),
                  "the page of a PageHost that left is on no host");
    }
    std::cout << "attach, the host destroyed by a request (" << static_cast<int>(call) << "): " << request << " requests\n";
    Check(request > 0u && request < 16u, "the call makes a request, and an end of them");
}

// A branch taken out of the host in a request of one of its controls, while that control joins: it stays out, that control too.
inline void TestRequestTakesTheJoiningBranchOut(GraphicsFixture& gpu)
{
    std::string failures;
    size_t request = 0u;
    for (; request < 16u; ++request)
    {
        Scene scene(gpu);
        scene.Settle();
        auto tree              = std::make_unique<DxUi::Panel>();
        DxUi::Panel* const top = tree.get();
        auto* const branch     = top->AddChild<Family>();
        std::unique_ptr<DxUi::Control> taken;
        scene.act   = [&] { taken = top->TakeChild(0u); };
        scene.pass  = request;
        scene.armed = true;
        scene.Show(std::move(tree));
        const bool ran = ! scene.armed;
        scene.armed    = false;
        scene.act      = nullptr;
        if (! ran)
            break;
        if (taken.get() != branch || ! StandsWholeOn(*branch, nullptr))
            failures += " " + std::to_string(request + 1u);
    }
    std::cout << "attach, the branch taken out by a request: " << request << " requests\n";
    Check(request > 0u && request < 16u, "the attach makes a request, and an end of them");
    Check(failures.empty(), ("a branch taken out while one of its controls joins leaves none on the host; the requests:" + failures).c_str());
}

// A transition that ends in a hide while it still holds the page an interrupted one kept: the application takes the PageHost out in a
// request of that ending, and destroys the host. Neither leaving page is left on it (a read of the destroyed host under the sanitizer).
inline void TestRequestOfAnEndingTransitionDestroysTheHost(GraphicsFixture& gpu, bool hidesParent)
{
    DxUi::Detail::SetPageSnapshotBudgetForTest(1000u); // the page that leaves is painted live, so a retarget keeps it
    const auto budget = wil::scope_exit([]() noexcept { DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt); });
    size_t request    = 0u;
    for (; request < 16u; ++request)
    {
        auto scene            = std::make_unique<Scene>(gpu);
        auto* const holder    = scene->Branch<DxUi::Panel>();
        auto* const pages     = holder->AddChild<DxUi::PageHost>();
        const auto pageBounds = D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f);
        pages->SetBounds(pageBounds);
        pages->SetPage(std::make_unique<Family>());
        const std::weak_ptr<int> retired = DxUi::GetControlLifetimeToken(*pages->GetPage());
        scene->Settle();
        pages->SetPage(std::make_unique<Family>());
        const std::weak_ptr<int> leaving = DxUi::GetControlLifetimeToken(*pages->GetPage());
        scene->Settle();
        pages->SetPage(std::make_unique<Family>());
        scene->Settle();
        Check(pages->HasActiveTransition() && ! retired.expired() && ! leaving.expired(), "an ending transition holds the page a retarget kept");
        std::unique_ptr<DxUi::Control> taken;
        scene->act = [&]
        {
            taken = holder->TakeChild(0u);
            scene.reset();
        };
        scene->pass  = request;
        scene->armed = true;
        if (hidesParent)
            holder->SetVisible(false);
        else
            pages->SetVisible(false);
        if (scene)
        {
            scene->armed = false;
            scene->act   = nullptr;
            break;
        }
        Check(taken.get() == pages && retired.expired() && leaving.expired() && ! pages->HasActiveTransition() && StandsWholeOn(*pages->GetPage(), nullptr),
              "a PageHost taken out as its transition ends has its page at rest, on no host");
    }
    std::cout << "attach, the host destroyed as a transition ends (" << hidesParent << "): " << request << " requests\n";
    Check(request > 0u && request < 16u, "the ending makes a request, and an end of them");
}

// Whether the caret of a focused field is hidden one blink later.
constexpr UINT kCaretBlinkMs = 530u;
[[nodiscard]] inline bool CaretBlinks(DxUi::ControlHost& host, const DxUi::Control& field)
{
    static_cast<void>(DxUi::CaretClockAccess::Tick(host, field, host.GetAnimationTickMs() + kCaretBlinkMs + 1u));
    return ! DxUi::CaretClockAccess::Shown(host, field);
}
// A panel put back on its host by a request made as its field leaves: the field has not left, and stays as it was. Where the request
// has given the focus to another field (`focusMoves`), the caret is that field's and stays so.
inline void TestPanelPutBackAsItLeavesKeepsItsCaret(GraphicsFixture& gpu, bool focusMoves)
{
    std::string failures;
    size_t request = 0u;
    for (; request < 16u; ++request)
    {
        Scene scene(gpu);
        DxUi::ControlHost& host = scene.view.Controls();
        // The system's own caret may be set not to blink.
        host.DebugSetCaretBlinkSettingsForTest(DxUi::ControlHost::CaretBlinkSettingsForTest{kCaretBlinkMs, 0u});
        auto* const moved   = scene.Branch<MovedPanel>();
        auto* const field   = moved->AddChild<DxUi::TextField>();
        auto* const another = scene.root->AddChild<DxUi::TextField>();
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 100.0f, 30.0f));
        another->SetBounds(D2D1::RectF(0.0f, 40.0f, 100.0f, 70.0f));
        scene.Settle();
        host.SetFocusControl(field);
        scene.Settle();
        scene.act = [&]
        {
            moved->PropagateHost(&host);
            if (focusMoves)
                host.SetFocusControl(another);
        };
        scene.pass  = request;
        scene.armed = true;
        moved->PropagateHost(nullptr);
        const bool ran = ! scene.armed;
        scene.armed    = false;
        scene.act      = nullptr;
        if (! ran)
            break;
        const DxUi::Control* const focused = focusMoves ? another : field;
        const DxUi::Control* const blurred = focusMoves ? field : another;
        if (! StandsWholeOn(*moved, &host) || host.GetFocusControl() != focused || CaretBlinks(host, *blurred) || ! CaretBlinks(host, *focused))
            failures += " " + std::to_string(request + 1u);
    }
    std::cout << "attach, a panel put back as it leaves (" << focusMoves << "): " << request << " requests\n";
    Check(request > 0u && request < 16u, "the panel that leaves makes a request, and an end of them");
    Check(failures.empty(), ("a panel put back as it leaves is whole, and the focused field alone has a blinking caret; the requests:" + failures).c_str());
}

// Ticks the view until it asks for nothing: a control that joins with a tick asked elsewhere is then the first to ask it for one, and
// that request reaches the application too.
inline void Quiet(Scene& scene)
{
    uint64_t now = scene.view.Controls().GetAnimationTickMs();
    scene.Settle();
    for (int turn = 0; turn < 8 && scene.view.Controls().DebugGetTickRequestCountForTest() != 0u; ++turn)
        AdvanceView(scene, now, 1000u);
    Check(scene.view.Controls().DebugGetTickRequestCountForTest() == 0u, "a view at rest asks for no tick");
}
// How a PageHost with a transition running goes straight from one host to another.
enum class StraightMove : uint8_t
{
    HoldsRetiredPage,  // its panel stays on the next host when it is told to be on none; a retarget kept a page
    HoldsOutgoingPage, // the same, with the page that leaves alone
};
// Each request of the host that is joined destroys the host that is left, while the PageHost joins: the transition has ended before
// its page joins, and no page of it is left on the destroyed host (a read of freed memory under the sanitizer).
inline void TestHostLeftGoesAsThePageHostJoinsAnother(GraphicsFixture& gpu, StraightMove move)
{
    DxUi::Detail::SetPageSnapshotBudgetForTest(1000u); // the page that leaves is painted live, so a retarget keeps it
    const auto budget = wil::scope_exit([]() noexcept { DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt); });
    std::string failures;
    size_t request = 0u;
    for (; request < 32u; ++request)
    {
        Scene other(gpu);
        DxUi::ControlHost* const joined = &other.view.Controls();
        auto left                       = std::make_unique<Scene>(gpu);
        auto* const middle              = left->Branch<DxUi::Panel>();
        auto* const holder              = middle->AddChild<MovedPanel>();
        auto* const pages               = holder->AddChild<DxUi::PageHost>();
        holder->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
        pages->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        std::vector<std::weak_ptr<int>> leaving;
        for (size_t page = 0u; page < (move == StraightMove::HoldsOutgoingPage ? 1u : 2u); ++page)
        {
            pages->SetPage(std::make_unique<Family>());
            leaving.push_back(DxUi::GetControlLifetimeToken(*pages->GetPage()));
            left->Settle();
        }
        auto last          = std::make_unique<WalkedPanel>(0u);
        auto* const walked = last.get();
        pages->SetPage(std::move(last));
        left->Settle();
        const auto alive = [](const std::weak_ptr<int>& page) noexcept { return ! page.expired(); };
        Check(pages->HasActiveTransition() && std::ranges::all_of(leaving, alive), "a PageHost that goes straight to another host holds the pages that leave");
        bool joinedEarly     = false;
        walked->hook->onJoin = [&] { joinedEarly = pages->HasActiveTransition(); };
        Quiet(other);
        other.act                                  = [&left] { left.reset(); };
        other.pass                                 = request;
        other.armed                                = true;
        holder->instead                            = joined;
        const std::unique_ptr<DxUi::Control> taken = left->root->TakeChild(0u);
        other.armed                                = false;
        other.act                                  = nullptr;
        const bool whole                           = DxUi::AssignAccess::Host(*pages) == joined && pages->GetPage() == walked && StandsWholeOn(*walked, joined);
        if (joinedEarly || ! whole || pages->HasActiveTransition() || std::ranges::any_of(leaving, alive))
            failures += " " + std::to_string(request + 1u);
        holder->instead = nullptr;
        holder->PropagateHost(nullptr);
        if (left)
            break;
    }
    std::cout << "attach, the host left destroyed as a PageHost joins another (" << static_cast<int>(move) << "): " << request << " requests\n";
    Check(request > 0u && request < 32u, "the host that is joined makes a request, and an end of them");
    Check(failures.empty(), ("a PageHost that goes straight to another host ends its transition before its page joins; the requests:" + failures).c_str());
}

// A child of a cleared panel that the application deletes as it leaves, and the host with it: the child is not read again, and the
// others leave the host.
inline void TestClearedChildGoesWithTheHost(GraphicsFixture& gpu)
{
    for (size_t place = 0u; place < 3u; ++place)
    {
        auto scene          = std::make_unique<Scene>(gpu);
        auto* const cleared = scene->Branch<DxUi::Panel>();
        size_t gone         = 0u;
        for (size_t index = 0u; index < 3u; ++index)
        {
            auto* const hook = cleared->AddChild<WalkHook>();
            hook->onLeave    = [&scene, &gone, hook, acts = index == place]
            {
                ++gone;
                if (! acts)
                    return;
                delete hook;
                scene.reset();
            };
        }
        cleared->ClearChildren();
        Check(! scene && gone == 3u, "every child of a cleared panel leaves a host destroyed after one of them");
    }
}

// A control that asked for a tick goes straight to another host, whose request destroys the host it left: it is on the next host by
// then, and the rest of its join is done. That host counts it among the controls whose hit testing it cannot see, and so reuses no
// hit result.
inline void TestJoinIsWholeWhenOnlyTheHostLeftGoes(GraphicsFixture& gpu)
{
    std::string failures;
    size_t request = 0u;
    for (; request < 16u; ++request)
    {
        Scene other(gpu);
        auto left          = std::make_unique<Scene>(gpu);
        auto* const moved  = left->Branch<MovedPanel>();
        auto* const ticked = moved->AddChild<WalkHook>();
        ticked->SetBounds(D2D1::RectF(0.0f, 0.0f, 100.0f, 30.0f)); // a control of no size is not ticked
        left->Settle();
        left->view.Controls().RequestAnimation(*ticked);
        Quiet(other);
        other.act                                  = [&left] { left.reset(); };
        other.pass                                 = request;
        other.armed                                = true;
        moved->instead                             = &other.view.Controls();
        const std::unique_ptr<DxUi::Control> taken = left->root->TakeChild(0u);
        other.armed                                = false;
        other.act                                  = nullptr;
        // The panel and its child are both of a type of the application.
        if (! StandsWholeOn(*moved, moved->instead) || moved->instead->DebugGetUnreportedHitControlCount() != 2u)
            failures += " " + std::to_string(request + 1u);
        moved->instead = nullptr;
        moved->PropagateHost(nullptr);
        if (left)
            break;
    }
    std::cout << "attach, the host left destroyed as a control joins another: " << request << " requests\n";
    Check(request > 0u && request < 16u, "the host that is joined makes a request, and an end of them");
    Check(failures.empty(), ("a control that has reached its next host joins it whole; the requests:" + failures).c_str());
}

// A control of the application that counts what a join asks for it: a layout, a preparation of its content and a tick.
struct JoinProbe final : public DxUi::Control
{
    JoinProbe()
    {
        EnableIntrinsicLayout();
        EnableContentPreparation();
    }
    JoinProbe(const JoinProbe&)            = delete;
    JoinProbe& operator=(const JoinProbe&) = delete;
    JoinProbe(JoinProbe&&)                 = delete;
    JoinProbe& operator=(JoinProbe&&)      = delete;
    void Paint(DxUi::ControlHost&) const override
    {
    }
    bool Tick(DxUi::ControlHost&, uint64_t) override
    {
        ++ticks;
        return false;
    }
    [[nodiscard]] HRESULT PrepareIntrinsicLayout(const DxUi::MeasureContext&) noexcept override
    {
        ++layouts;
        return S_OK;
    }
    [[nodiscard]] HRESULT PrepareContent(DxUi::ControlHost&) noexcept override
    {
        ++contents;
        return S_OK;
    }
    size_t layouts  = 0u;
    size_t contents = 0u;
    size_t ticks    = 0u;
};
// A request made while a control joins a host takes its panel out, and a request made as that control leaves puts the panel back: the
// control has then not left, and the join that was running is over. It is counted among the controls whose hit testing the host cannot
// see, and has its layout, its content's preparation and its tick, whichever two requests act.
inline void TestJoinIsWholeWhenThePanelIsOutAndBack(GraphicsFixture& gpu)
{
    std::string failures;
    size_t request = 0u;
    size_t pairs   = 0u;
    for (bool ran = true; ran && request < 16u; request += ran ? 1u : 0u)
    {
        bool ranBack = true;
        for (size_t back = 0u; ran && ranBack && back < 16u; ++back)
        {
            Scene scene(gpu);
            DxUi::ControlHost& host = scene.view.Controls();
            auto* const moved       = scene.Branch<MovedPanel>();
            auto* const probe       = moved->AddChild<JoinProbe>();
            probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 100.0f, 30.0f)); // a control of no size is not ticked
            scene.Settle();
            host.RequestAnimation(*probe);
            moved->PropagateHost(nullptr);
            Quiet(scene);
            const size_t layouts  = probe->layouts;
            const size_t contents = probe->contents;
            const size_t ticks    = probe->ticks;
            scene.act             = [&]
            {
                scene.Settle(); // the requests of the panel's leaving reach the application too
                scene.act   = [&] { moved->PropagateHost(&host); };
                scene.pass  = back;
                scene.armed = true;
                moved->PropagateHost(nullptr);
                ranBack     = ! scene.armed;
                scene.armed = false;
                scene.act   = nullptr;
                if (! ranBack)
                    moved->PropagateHost(&host);
            };
            scene.pass  = request;
            scene.armed = true;
            moved->PropagateHost(&host);
            ran                  = ! scene.armed && ! scene.act;
            scene.armed          = false;
            scene.act            = nullptr;
            const std::string at = " " + std::to_string(request + 1u) + "/" + std::to_string(back + 1u);
            // The panel and its child are both of a type of the application.
            if (! StandsWholeOn(*moved, &host) || host.DebugGetUnreportedHitControlCount() != 2u)
                failures += at + " (count " + std::to_string(host.DebugGetUnreportedHitControlCount()) + ")";
            Quiet(scene);
            if (probe->layouts == layouts || probe->contents == contents || probe->ticks == ticks)
                failures += at + " (layouts " + std::to_string(probe->layouts - layouts) + ", contents " + std::to_string(probe->contents - contents) +
                            ", ticks " + std::to_string(probe->ticks - ticks) + ")";
            pairs += ran && ranBack ? 1u : 0u;
        }
    }
    std::cout << "attach, a panel out and back in requests of its child's join: " << request << " requests, " << pairs << " pairs\n";
    Check(request > 0u && request < 16u && pairs > request, "the join and the leaving in it make requests, and an end of them");
    Check(failures.empty(), ("a control whose panel is out and back while it joins has joined whole; the two requests:" + failures).c_str());
}

// A type of the application whose override keeps from the library a "no host" that comes while another host change of it runs, or
// every one.
template <typename TBase> struct KeepsNoHost final : public TBase
{
    explicit KeepsNoHost(bool keepsEvery = false) : always(keepsEvery)
    {
    }
    KeepsNoHost(const KeepsNoHost&)            = delete;
    KeepsNoHost& operator=(const KeepsNoHost&) = delete;
    KeepsNoHost(KeepsNoHost&&)                 = delete;
    KeepsNoHost& operator=(KeepsNoHost&&)      = delete;
    void Paint(DxUi::ControlHost&) const override
    {
    }
    void PropagateHost(DxUi::ControlHost* host) noexcept override
    {
        if (! host && (moving || always))
        {
            ++kept;
            return;
        }
        const std::weak_ptr<int> lifetime = this->GetLifetimeToken();
        moving                            = true;
        TBase::PropagateHost(host);
        if (! lifetime.expired())
            moving = false;
    }
    bool moving = false;
    bool always = false;
    size_t kept = 0u;
};
// The host is destroyed by a request made as such a control leaves it: neither the control nor its children name that host afterwards,
// so nothing reads it, their own destruction included.
template <typename TBase> void TestHostGoesWithADetachKeptFromTheLibrary(GraphicsFixture& gpu)
{
    size_t request = 0u;
    size_t kept    = 0u;
    for (; request < 16u; ++request)
    {
        auto scene          = std::make_unique<Scene>(gpu);
        auto* const leaving = scene->Branch<KeepsNoHost<TBase>>();
        if constexpr (std::is_same_v<TBase, DxUi::Panel>)
        {
            leaving->template AddChild<JoinProbe>();
            leaving->template AddChild<DxUi::Panel>()->template AddChild<JoinProbe>();
        }
        scene->Settle();
        scene->view.Controls().RequestAnimation(*leaving);
        scene->Settle();
        Check(scene->view.Controls().DebugGetTickRequestCountForTest() != 0u, "the control leaves with a tick asked for");
        scene->act                                 = [&scene] { scene.reset(); };
        scene->pass                                = request;
        scene->armed                               = true;
        const std::unique_ptr<DxUi::Control> taken = scene->root->TakeChild(0u);
        if (scene)
        {
            scene->armed = false;
            scene->act   = nullptr;
            break;
        }
        kept += leaving->kept;
        Check(taken.get() == leaving && StandsWholeOn(*leaving, nullptr),
              "a control that kept its detach from the library is on no host once the host is gone");
    }
    std::cout << "attach, the host destroyed with a detach kept from the library: " << request << " requests, " << kept << " kept\n";
    Check(request > 0u && request < 16u && kept > 0u, "the control that leaves makes a request, and an end of them; it keeps a detach");
}
// Where a panel that keeps a detach stands in a tree that joins the host.
enum class KeptBelow : uint8_t
{
    WalkingInAnExpander, // a collapsed Expander's content, no logical child, which keeps the detach only while its own join runs
    PassingPanel,        // a child of a plain panel, which passes the call on; it keeps every detach
    PassingExpander,     // a collapsed Expander's content; it keeps every detach
    WalkingOutOfTheTree, // the request takes it out of its panel first, which it keeps: only its own running join still names it
};
// Each request of the join destroys the host: no control of the tree names it afterwards, the panel that kept its detach included.
inline void TestHostGoesWithADetachKeptBelow(GraphicsFixture& gpu, KeptBelow place)
{
    std::string failures;
    size_t request = 0u;
    size_t kept    = 0u;
    for (; request < 64u; ++request)
    {
        auto scene         = std::make_unique<Scene>(gpu);
        const auto top     = std::make_unique<MovedPanel>();
        const bool inPanel = place == KeptBelow::PassingPanel || place == KeptBelow::WalkingOutOfTheTree;
        using Keeper       = KeepsNoHost<DxUi::Panel>;
        auto* const holder = inPanel ? top->AddChild<DxUi::Panel>() : nullptr;
        auto* const keeper = holder ? holder->AddChild<Keeper>() : top->AddChild<DxUi::Expander>()->SetContent<Keeper>();
        keeper->always     = place == KeptBelow::PassingPanel || place == KeptBelow::PassingExpander;
        keeper->AddChild<JoinProbe>();
        top->AddChild<JoinProbe>(); // joins last: its requests come when the panel has joined whole
        std::unique_ptr<DxUi::Control> taken;
        scene->Settle();
        scene->act = [&]
        {
            if (place == KeptBelow::WalkingOutOfTheTree)
                taken = holder->TakeChild(0u);
            scene.reset();
        };
        scene->pass  = request;
        scene->armed = true;
        top->PropagateHost(&scene->view.Controls());
        if (scene)
        {
            scene->armed   = false;
            scene->act     = nullptr;
            keeper->always = false;
            top->PropagateHost(nullptr);
            break;
        }
        kept += keeper->kept;
        if (taken)
            static_cast<void>(holder->CompactChildren()); // the empty slot it left
        if (! StandsWholeOn(*top, nullptr) || (taken && ! StandsWholeOn(*taken, nullptr)))
            failures += " " + std::to_string(request + 1u);
    }
    std::cout << "attach, the host destroyed with a detach kept below (" << static_cast<int>(place) << "): " << request << " requests, " << kept
              << " kept, left on the host after:" << failures << std::endl;
    Check(request > 0u && request < 64u && kept > 0u, "the tree that joins makes a request, and an end of them; its panel keeps a detach");
    Check(failures.empty(), ("a tree that joins a host destroyed meanwhile is whole on no host; the requests:" + failures).c_str());
}
// ClearChildren still holds a panel that has left, with a control below it that kept its detach, when the next child destroys the host.
inline void TestHostGoesWithADetachKeptBelowAClearedChild(GraphicsFixture& gpu)
{
    auto scene          = std::make_unique<Scene>(gpu);
    auto* const cleared = scene->Branch<DxUi::Panel>();
    auto* const keeper  = cleared->AddChild<DxUi::Panel>()->AddChild<KeepsNoHost<DxUi::Panel>>();
    keeper->always      = true;
    keeper->AddChild<JoinProbe>();
    size_t kept                            = 0u;
    bool whole                             = false;
    cleared->AddChild<WalkHook>()->onLeave = [&]
    {
        kept = keeper->kept;
        scene.reset();
        whole = StandsWholeOn(*keeper, nullptr);
    };
    cleared->ClearChildren();
    Check(! scene && kept == 1u && whole, "a control that kept its detach below a cleared child is on no host once the host is gone");
}

// ---- 8. A control that follows its parent while the application goes on moving it ---------------------------------------------
// A panel of the application, with children, that runs its code each time it has changed host (told whether it is on one), and once
// as it cancels its preparation: it is then still on the host it leaves. Told to be on no host, it goes to `instead`.
struct FollowHook final : public DxUi::Panel
{
    FollowHook(std::function<void(bool)> change, std::function<void()> cancel, DxUi::ControlHost* insteadOfNone = nullptr)
        : onChange(std::move(change)),
          onCancel(std::move(cancel)),
          instead(insteadOfNone)
    {
        EnableVisualContentPreparation();
        AddChild<DxUi::Label>(L"Below");
        AddChild<DxUi::Panel>()->AddChild<JoinProbe>();
    }
    FollowHook(const FollowHook&)            = delete;
    FollowHook& operator=(const FollowHook&) = delete;
    FollowHook(FollowHook&&)                 = delete;
    FollowHook& operator=(FollowHook&&)      = delete;
    void PropagateHost(DxUi::ControlHost* host) noexcept override
    {
        const DxUi::ControlHost* const before = GetHost();
        DxUi::Panel::PropagateHost(host ? host : instead);
        if (GetHost() != before && onChange)
            onChange(GetHost() != nullptr);
    }
    void CancelVisualContentPreparation() noexcept override
    {
        if (onCancel)
            std::exchange(onCancel, {})();
    }
    std::function<void(bool)> onChange;
    std::function<void()> onCancel;
    DxUi::ControlHost* instead = nullptr;
};
// The child's join moves its panel to a second host. Before the child has followed it there, its cancellation, or each request of the
// first host in turn, takes the panel out and destroys that second host: the child's move is cut short. It ends on no host, as its
// panel, and nothing reads the first host once that is gone too.
inline void TestAttachFollowsAParentWhoseNextHostGoes(GraphicsFixture& gpu, bool byRequest)
{
    std::string failures;
    size_t request = 0u;
    for (bool ran = true; ran && request < 16u;)
    {
        Scene later(gpu);
        auto left          = std::make_unique<Scene>(gpu);
        auto next          = std::make_unique<Scene>(gpu);
        auto* const middle = left->Branch<DxUi::Panel>();
        auto* const parent = middle->AddChild<DxUi::Panel>();
        std::unique_ptr<DxUi::Control> taken;
        const std::function<void()> cut = [&]
        {
            taken = middle->TakeChild(0u);
            next.reset();
        };
        bool moved       = false;
        const auto moves = [&](bool)
        {
            if (std::exchange(moved, true))
                return;
            next->Show(left->root->TakeChild(0u));
            if (! byRequest)
                return;
            left->Settle();
            left->act   = cut;
            left->pass  = request;
            left->armed = true;
        };
        const auto* const child = parent->AddChild<FollowHook>(moves, byRequest ? std::function<void()>{} : cut);
        left->armed             = false;
        left->act               = nullptr;
        ran                     = ! next;
        const bool whole        = child && StandsWholeOn(*parent, ran ? nullptr : &next->view.Controls());
        std::cout << "attach, the parent's next host destroyed (" << (byRequest ? "request " + std::to_string(request + 1u) : "cancellation") << "): destroyed "
                  << ran << ", on its parent's host " << whole << std::endl;
        if (! whole)
            failures += " " + std::to_string(request + 1u);
        if (! ran)
            break;
        left.reset(); // the host the child joined first
        later.Show(std::move(taken));
        later.Settle();
        if (! StandsWholeOn(*parent, &later.view.Controls()))
            failures += " " + std::to_string(request + 1u) + " (later host)";
        ++request;
        if (! byRequest)
            break;
    }
    Check(request > 0u && request < 16u, "the application destroys the parent's next host, and an end of the requests");
    Check(failures.empty(), ("a control whose parent's next host goes ends on its parent's host; the requests:" + failures).c_str());
}

// How the application moves the panel, without end, while a child joins it.
enum class Restless : uint8_t
{
    AtEachJoin,   // to the other of two hosts each time the child joins one
    AtEachChange, // the same, also each time the child leaves for no host
    InAndOut,     // out of its host, and back on it, at each change of the child
};
// Moves `parent` as `how` says, `most` times at the most, between `one` and `two`.
struct RestlessMoves final
{
    void operator()(bool joined)
    {
        if (moves == most || (how == Restless::AtEachJoin && ! joined))
            return;
        ++moves;
        const bool onOne = DxUi::AssignAccess::Host(*parent) == one;
        DxUi::ControlModelQueryAccess::ChildPropagateHost(*parent, ! onOne ? one : how == Restless::InAndOut ? nullptr : two);
    }
    DxUi::Control* parent  = nullptr;
    DxUi::ControlHost* one = nullptr;
    DxUi::ControlHost* two = nullptr;
    Restless how           = Restless::AtEachJoin;
    size_t most            = 100u; // an attach without a bound ends here, and fails
    size_t moves           = 0u;
};
// The attach returns all the same, and leaves the child, with what is below it, on no host that its panel is not on, also where the
// child answers "no host" by going to a third one. Nothing reads the hosts destroyed next, and the child joins the next one its
// panel is put on.
inline void TestAttachToARestlessParentEnds(GraphicsFixture& gpu, Restless how, bool redirects)
{
    auto one   = std::make_unique<Scene>(gpu);
    auto third = std::make_unique<Scene>(gpu);
    Scene two(gpu);
    const auto parent = std::make_unique<MovedPanel>();
    parent->PropagateHost(&one->view.Controls());
    RestlessMoves restless{.parent = parent.get(), .one = &one->view.Controls(), .two = &two.view.Controls(), .how = how};
    auto* const child =
        parent->AddChild<FollowHook>([&restless](bool joined) { restless(joined); }, std::function<void()>{}, redirects ? &third->view.Controls() : nullptr);
    Check(child != nullptr, "a panel that moves at each host change of its child takes the child");
    child->onChange                           = nullptr;
    child->instead                            = nullptr;
    const DxUi::ControlHost* const childHost  = DxUi::AssignAccess::Host(*child);
    const DxUi::ControlHost* const parentHost = DxUi::AssignAccess::Host(*parent);
    const bool sound                          = (! childHost || childHost == parentHost) && StandsWholeOn(*child, childHost);
    std::cout << "attach, a restless parent (" << static_cast<int>(how) << (redirects ? ", a third host" : "") << "): " << restless.moves << " moves, child on "
              << (! childHost                            ? "no host"
                  : childHost == parentHost              ? "its parent's host"
                  : childHost == &third->view.Controls() ? "the third host"
                                                         : "another host")
              << ", parent on " << (parentHost ? "a host" : "no host") << std::endl;
    third.reset();
    parent->PropagateHost(nullptr);
    one.reset();
    parent->PropagateHost(&two.view.Controls());
    const bool joins = StandsWholeOn(*parent, &two.view.Controls());
    parent->PropagateHost(nullptr);
    Check(restless.moves > 1u && restless.moves < restless.most, "an attach whose application moves the panel at each host change ends by itself");
    Check(sound, "a control whose panel does not come to rest is, whole, on no host its panel is not on");
    Check(joins, "the control joins the next host its panel is put on");
}
// SetPage refuses a page that such an attach left on no host, when the PageHost is on one; a PageHost on no host takes it.
inline void TestSetPageOnARestlessPageHost(GraphicsFixture& gpu, bool endsOnAHost)
{
    Scene one(gpu);
    Scene two(gpu);
    DxUi::PageHost pages;
    DxUi::ControlModelQueryAccess::ChildPropagateHost(pages, &one.view.Controls());
    RestlessMoves restless{.parent = &pages,
                           .one    = &one.view.Controls(),
                           .two    = &two.view.Controls(),
                           .how    = endsOnAHost ? Restless::AtEachJoin : Restless::InAndOut,
                           .most   = endsOnAHost ? 100u : 5u}; // the fifth takes the PageHost out: the page has followed four times
    auto page        = std::make_unique<FollowHook>([&restless](bool joined) { restless(joined); }, std::function<void()>{});
    auto* const told = page.get();
    pages.SetPage(std::move(page));
    const bool taken = pages.GetPage() == told;
    std::cout << "attach, a restless PageHost: " << restless.moves << " moves, on a host " << (DxUi::AssignAccess::Host(pages) != nullptr)
              << ", takes the page " << taken << std::endl;
    Check(restless.moves == 5u && (DxUi::AssignAccess::Host(pages) != nullptr) == endsOnAHost, "the PageHost moves five times");
    Check(taken != endsOnAHost, "a page on no host is refused by a PageHost on a host, and taken by one on none");
    Check(! taken || StandsWholeOn(*told, nullptr), "the page taken is on no host, as its PageHost");
    if (taken)
        told->onChange = nullptr;
    DxUi::ControlModelQueryAccess::ChildPropagateHost(pages, nullptr);
}

// A control that does not join the host of its panel, which does not move: it joins none, or another one.
struct ElsewhereHook final : public DxUi::Control
{
    explicit ElsewhereHook(DxUi::ControlHost* other) : elsewhere(other)
    {
    }
    ElsewhereHook(const ElsewhereHook&)            = delete;
    ElsewhereHook& operator=(const ElsewhereHook&) = delete;
    ElsewhereHook(ElsewhereHook&&)                 = delete;
    ElsewhereHook& operator=(ElsewhereHook&&)      = delete;
    void Paint(DxUi::ControlHost&) const override
    {
    }
    void PropagateHost(DxUi::ControlHost* host) noexcept override
    {
        ++calls;
        if (elsewhere)
            DxUi::Control::PropagateHost(host ? elsewhere : nullptr);
    }
    DxUi::ControlHost* elsewhere = nullptr;
    size_t calls                 = 0u;
};
inline void TestAttachOfAControlThatDoesNotJoin(GraphicsFixture& gpu)
{
    Scene scene(gpu);
    auto other              = std::make_unique<Scene>(gpu);
    auto* const parent      = scene.Branch<DxUi::Panel>();
    const auto* const none  = parent->AddChild<ElsewhereHook>(nullptr);
    const auto* const there = parent->AddChild<ElsewhereHook>(&other->view.Controls());
    Check(none && there, "a panel takes a control that does not join its host");
    const bool off = ! DxUi::AssignAccess::Host(*none) && ! DxUi::AssignAccess::Host(*there);
    std::cout << "attach, a control that does not join: " << none->calls << " and " << there->calls << " calls, on no host " << off << std::endl;
    const size_t noneCalls  = none->calls;
    const size_t thereCalls = there->calls;
    other.reset();
    parent->ClearChildren();
    Check(off, "a control that does not join its panel's host ends the attach on no host");
    Check(noneCalls == 5u && thereCalls == 6u, "the attach asks it to follow four times, and one that is on another host to leave it");
}

// A control whose override keeps every "no host" from the library does not follow its panel out of the host, itself or `below` a
// control that does: the library takes it off, and nothing reads that host once it is gone.
struct KeepingFamily final : public DxUi::Panel
{
    KeepingFamily() : keeper(AddChild<KeepsNoHost<DxUi::Panel>>(true))
    {
        keeper->AddChild<JoinProbe>();
    }
    KeepingFamily(const KeepingFamily&)            = delete;
    KeepingFamily& operator=(const KeepingFamily&) = delete;
    KeepingFamily(KeepingFamily&&)                 = delete;
    KeepingFamily& operator=(KeepingFamily&&)      = delete;
    KeepsNoHost<DxUi::Panel>* keeper;
};
inline void TestAttachTakesAControlThatKeepsItsDetachOffTheHost(GraphicsFixture& gpu, bool below)
{
    std::string failures;
    size_t request = 0u;
    size_t kept    = 0u;
    for (; request < 16u; ++request)
    {
        auto scene         = std::make_unique<Scene>(gpu);
        auto* const parent = scene->Branch<DxUi::Panel>();
        scene->pass        = request;
        scene->keep        = true;
        const auto* keeper = static_cast<const KeepsNoHost<DxUi::Panel>*>(nullptr);
        bool present       = false;
        const bool out     = scene->Run(
            [&]
        {
            if (below)
            {
                const auto* const family = parent->AddChild<KeepingFamily>();
                keeper                   = family ? family->keeper : nullptr;
            }
            else
                keeper = parent->AddChild<KeepsNoHost<DxUi::Panel>>(true);
            return keeper != nullptr;
        },
            present);
        if (! out)
            break;
        const std::unique_ptr<DxUi::Control> branch = std::move(scene->kept);
        kept += present ? keeper->kept : 0u;
        if (! present || ! StandsWholeOn(*branch, nullptr))
            failures += " " + std::to_string(request + 1u);
        scene.reset(); // the host the parent left; the branch goes after it
    }
    std::cout << "attach, a control that keeps its detach" << (below ? " below" : "") << ": " << request << " requests, " << kept
              << " kept, left on the host:" << failures << std::endl;
    Check(request > 0u && request < 16u && kept > 0u, "the attach makes requests, and an end of them; the control keeps a detach");
    Check(failures.empty(), ("a control that keeps its detach is off the host its panel left; the requests:" + failures).c_str());
}

// A rich editor put back on its host by a request made as it leaves: the title it was showing as a tooltip is closed, as for an editor
// that has left, and the pointer's next move over the link asks for it again. A request made before the editor's own leaving leaves
// it to the host, which closes nothing.
inline void TestRichTitlePutBackAsItLeavesIsClosed(GraphicsFixture& gpu)
{
    std::string shown;
    std::string failures;
    size_t request = 0u;
    for (; request < 16u; ++request)
    {
        Scene scene(gpu);
        DxUi::ControlHost& host = scene.view.Controls();
        auto* const moved       = scene.Branch<MovedPanel>();
        auto* const editor      = moved->AddChild<DxUi::RichTextEditor>(L"[link](https://example.test \"Link title\")");
        editor->SetMarkdownAnalysisProfile(DxUi::RichText::MarkdownProfile::RichMarkdown);
        editor->SetMarkdownRenderingEnabled(true);
        editor->SetReadOnly(true);
        editor->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
        const auto prepare = [&scene]
        {
            scene.preparing = true;
            Hr(PrepareRichEmbeddedContent(scene.view, Scene::kWidth, Scene::kHeight), "prepare the rich title's view");
            scene.preparing = false;
        };
        prepare();
        const auto document = editor->GetAcknowledgedSemanticDocument(host);
        const auto link = std::ranges::find_if(document->Elements(), [](const auto& element) { return element.role == DxUi::RichText::SemanticRole::Link; });
        Check(link != document->Elements().end(), "the rich title has a link");
        const auto bounds = editor->GetSemanticElementBounds(host, static_cast<size_t>(link - document->Elements().begin()));
        Check(bounds.has_value(), "the link has prepared bounds");
        const D2D1_POINT_2F over = D2D1::Point2F((bounds->left + bounds->right) * 0.5f, (bounds->top + bounds->bottom) * 0.5f);
        scene.view.DispatchPointer({DxUi::PointerAction::Move, over.x, over.y});
        Check(host.DebugAdvanceTooltipDelayForTest(), "the rich title is shown");
        prepare();
        Check(host.GetTooltipText() == L"Link title", "the rich title shows before the panel leaves");
        scene.act   = [&] { moved->PropagateHost(&host); };
        scene.pass  = request;
        scene.armed = true;
        moved->PropagateHost(nullptr);
        const bool ran = ! scene.armed;
        scene.armed    = false;
        scene.act      = nullptr;
        if (! ran)
            break;
        const bool closed = ! host.HasTooltip() && host.DebugGetPendingTooltipText().empty();
        shown += closed ? '-' : 'T';
        prepare();
        if (closed && (host.HasTooltip() || ! host.DebugGetPendingTooltipText().empty()))
            failures += " " + std::to_string(request + 1u) + " (shown again by itself)";
        scene.view.DispatchPointer({DxUi::PointerAction::Move, over.x + 1.0f, over.y});
        if (! StandsWholeOn(*moved, &host) || (host.DebugGetPendingTooltipText() != L"Link title" && host.GetTooltipText() != L"Link title"))
            failures += " " + std::to_string(request + 1u);
    }
    std::cout << "attach, a rich title's editor put back as it leaves: " << request << " requests, title shown after each " << shown << '\n';
    Check(request > 0u && request < 16u, "the editor's panel that leaves makes a request, and an end of them");
    Check(shown.ends_with('-') && shown.find("-T") == std::string::npos, "a rich title is closed from the request of the editor's own leaving on");
    Check(failures.empty(), ("a closed rich title stays closed until the pointer moves over its link; the requests:" + failures).c_str());
}

inline const std::pair<std::wstring_view, void (*)(GraphicsFixture&)> kTests[]{
    {L"TestAddChildLetsTheApplicationDestroyTheParent", &TestAddChildLetsTheApplicationDestroyTheParent},
    {L"TestAttachedSubtreeCallbackDestroysTheParent", &TestAttachedSubtreeCallbackDestroysTheParent},
    {L"TestOtherAttachesLetTheApplicationDestroyTheParent", &TestOtherAttachesLetTheApplicationDestroyTheParent},
    {L"TestAttachFollowsAParentTakenOutOfItsHost", &TestAttachFollowsAParentTakenOutOfItsHost},
    {L"TestPageAttachFollowsAPageHostTakenOutOfItsHost", &TestPageAttachFollowsAPageHostTakenOutOfItsHost},
    {L"TestAttachFollowsAParentToAnotherHost", &TestAttachFollowsAParentToAnotherHost},
    {L"TestFollowingAParentLetsTheApplicationDestroyIt", &TestFollowingAParentLetsTheApplicationDestroyIt},
    {L"TestRadioButtonsAddItemReturnsNull", &TestRadioButtonsAddItemReturnsNull},
    {L"TestToolbarAddButtonReturnsNull", &TestToolbarAddButtonReturnsNull},
    {L"TestToolbarAddToggleButtonReturnsNull", &TestToolbarAddToggleButtonReturnsNull},
    {L"TestToolbarAddSeparatorReturns", &TestToolbarAddSeparatorReturns},
    {L"TestExpanderContentDestroyedByItsArrange", &TestExpanderContentDestroyedByItsArrange},
    {L"TestLandedPageDestroysThePageHost", &TestLandedPageDestroysThePageHost},
    {L"TestRetiredPageDestroysThePageHost", &TestRetiredPageDestroysThePageHost},
    {L"TestPanelLeavesAndIsPutBack", [](GraphicsFixture& gpu) { TestPanelMovesInItsOwnWalk(gpu, PanelMove::LeavesAndIsPutBack); }},
    {L"TestPanelJoinsAndIsTakenOut", [](GraphicsFixture& gpu) { TestPanelMovesInItsOwnWalk(gpu, PanelMove::JoinsAndIsTakenOut); }},
    {L"TestPanelJoinsAndIsPutBack", [](GraphicsFixture& gpu) { TestPanelMovesInItsOwnWalk(gpu, PanelMove::JoinsAndIsPutBack); }},
    {L"TestPanelChildDestroysTheHostItJoins", [](GraphicsFixture& gpu) { TestPanelChildDestroysTheHost(gpu, true); }},
    {L"TestPanelChildDestroysTheHostItLeaves", [](GraphicsFixture& gpu) { TestPanelChildDestroysTheHost(gpu, false); }},
    {L"TestExpanderMovesInItsOwnWalk", &TestExpanderMovesInItsOwnWalk},
    {L"TestRequestOfAddChildDestroysTheHost", [](GraphicsFixture& gpu) { TestRequestDestroysTheHost(gpu, HostRequest::AddChild); }},
    {L"TestRequestOfTakeChildDestroysTheHost", [](GraphicsFixture& gpu) { TestRequestDestroysTheHost(gpu, HostRequest::TakeChild); }},
    {L"TestRequestOfSetPageDestroysTheHost", [](GraphicsFixture& gpu) { TestRequestDestroysTheHost(gpu, HostRequest::SetPage); }},
    {L"TestRequestTakesTheJoiningBranchOut", &TestRequestTakesTheJoiningBranchOut},
    {L"TestRequestOfAHiddenPageHostDestroysTheHost", [](GraphicsFixture& gpu) { TestRequestOfAnEndingTransitionDestroysTheHost(gpu, false); }},
    {L"TestRequestOfAHiddenParentDestroysTheHost", [](GraphicsFixture& gpu) { TestRequestOfAnEndingTransitionDestroysTheHost(gpu, true); }},
    {L"TestLaterMoveOutlivesTheHostLeftFirst", [](GraphicsFixture& gpu) { TestLaterMoveOutlivesTheHostLeftFirst(gpu, false); }},
    {L"TestLaterRemovalOutlivesTheHostLeftFirst", [](GraphicsFixture& gpu) { TestLaterMoveOutlivesTheHostLeftFirst(gpu, true); }},
    {L"TestClearChildrenDestroysTheHost", &TestClearChildrenDestroysTheHost},
    {L"TestRequestOfClearChildrenDestroysTheHost", &TestRequestOfClearChildrenDestroysTheHost},
    {L"TestTransitionEndsWhenThePageHostGoesStraightToAnother", [](GraphicsFixture& gpu) { TestTransitionEndsWhenThePageHostChangesHost(gpu, false); }},
    {L"TestTransitionEndsWhenItsPagePutsThePageHostOnAnother", [](GraphicsFixture& gpu) { TestTransitionEndsWhenThePageHostChangesHost(gpu, true); }},
    {L"TestPanelPutBackAsItLeavesKeepsItsCaret", [](GraphicsFixture& gpu) { TestPanelPutBackAsItLeavesKeepsItsCaret(gpu, false); }},
    {L"TestPanelPutBackAsItLeavesLeavesTheCaretToTheFocus", [](GraphicsFixture& gpu) { TestPanelPutBackAsItLeavesKeepsItsCaret(gpu, true); }},
    {L"TestHostLeftGoesAsAPageHostWithARetiredPageJoins",
     [](GraphicsFixture& gpu) { TestHostLeftGoesAsThePageHostJoinsAnother(gpu, StraightMove::HoldsRetiredPage); }},
    {L"TestHostLeftGoesAsAPageHostWithAnOutgoingPageJoins",
     [](GraphicsFixture& gpu) { TestHostLeftGoesAsThePageHostJoinsAnother(gpu, StraightMove::HoldsOutgoingPage); }},
    {L"TestClearedChildGoesWithTheHost", &TestClearedChildGoesWithTheHost},
    {L"TestJoinIsWholeWhenOnlyTheHostLeftGoes", &TestJoinIsWholeWhenOnlyTheHostLeftGoes},
    {L"TestJoinIsWholeWhenThePanelIsOutAndBack", &TestJoinIsWholeWhenThePanelIsOutAndBack},
    {L"TestHostGoesWithAControlsKeptDetach", &TestHostGoesWithADetachKeptFromTheLibrary<DxUi::Control>},
    {L"TestHostGoesWithAPanelsKeptDetach", &TestHostGoesWithADetachKeptFromTheLibrary<DxUi::Panel>},
    {L"TestHostGoesWithACollapsedContentsKeptDetach", [](GraphicsFixture& gpu) { TestHostGoesWithADetachKeptBelow(gpu, KeptBelow::WalkingInAnExpander); }},
    {L"TestHostGoesWithADetachKeptBelowAPassingPanel", [](GraphicsFixture& gpu) { TestHostGoesWithADetachKeptBelow(gpu, KeptBelow::PassingPanel); }},
    {L"TestHostGoesWithADetachKeptBelowAPassingExpander", [](GraphicsFixture& gpu) { TestHostGoesWithADetachKeptBelow(gpu, KeptBelow::PassingExpander); }},
    {L"TestHostGoesWithAWalkingPanelTakenOut", [](GraphicsFixture& gpu) { TestHostGoesWithADetachKeptBelow(gpu, KeptBelow::WalkingOutOfTheTree); }},
    {L"TestHostGoesWithADetachKeptBelowAClearedChild", &TestHostGoesWithADetachKeptBelowAClearedChild},
    {L"TestAttachWhoseCancellationDestroysTheNextHost", [](GraphicsFixture& gpu) { TestAttachFollowsAParentWhoseNextHostGoes(gpu, false); }},
    {L"TestAttachWhoseRequestDestroysTheNextHost", [](GraphicsFixture& gpu) { TestAttachFollowsAParentWhoseNextHostGoes(gpu, true); }},
    {L"TestAttachEndsWhenThePanelMovesAtEachJoin", [](GraphicsFixture& gpu) { TestAttachToARestlessParentEnds(gpu, Restless::AtEachJoin, false); }},
    {L"TestAttachEndsWhenThePanelMovesAtEachChange", [](GraphicsFixture& gpu) { TestAttachToARestlessParentEnds(gpu, Restless::AtEachChange, false); }},
    {L"TestAttachEndsWhenThePanelGoesInAndOut", [](GraphicsFixture& gpu) { TestAttachToARestlessParentEnds(gpu, Restless::InAndOut, false); }},
    {L"TestAttachEndsWhenTheControlGoesToAThirdHost", [](GraphicsFixture& gpu) { TestAttachToARestlessParentEnds(gpu, Restless::AtEachJoin, true); }},
    {L"TestSetPageRefusesThePageOfARestlessPageHost", [](GraphicsFixture& gpu) { TestSetPageOnARestlessPageHost(gpu, true); }},
    {L"TestSetPageOnAPageHostThatEndsOnNoHost", [](GraphicsFixture& gpu) { TestSetPageOnARestlessPageHost(gpu, false); }},
    {L"TestAttachTakesAControlThatKeepsItsDetachOffTheHost", [](GraphicsFixture& gpu) { TestAttachTakesAControlThatKeepsItsDetachOffTheHost(gpu, false); }},
    {L"TestAttachTakesAControlBelowThatKeepsItsDetachOffTheHost", [](GraphicsFixture& gpu) { TestAttachTakesAControlThatKeepsItsDetachOffTheHost(gpu, true); }},
    {L"TestAttachOfAControlThatDoesNotJoin", &TestAttachOfAControlThatDoesNotJoin},
    {L"TestRichTitlePutBackAsItLeavesIsClosed", &TestRichTitlePutBackAsItLeavesIsClosed},
    {L"TestClearedPanelDestroyedBelowASibling", &TestClearedPanelDestroyedBelowASibling},
};

inline void RunAll(GraphicsFixture& gpu)
{
    for (const auto& [name, test] : kTests)
        test(gpu);
}

// --test-attach-parent-destroyed <name|all>: returns 1 for an unknown name.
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
        std::wcerr << L"unknown attach parent destroyed test: " << name << L"\n";
    return ran ? 0 : 1;
}
} // namespace AttachParentDestroyedTests
