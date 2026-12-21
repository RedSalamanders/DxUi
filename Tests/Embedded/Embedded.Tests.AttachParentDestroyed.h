#pragma once
// The application destroys a parent while a child attaches to it (Specs/Rendering/Rendering_EmbeddedD3D11.md, the borrowed
// preparation callback), on the embedded host, WARP. Included once from Embedded.Tests.Embedded.cpp; uses Check, Hr and
// StoppedTestClock from there. The Embedded suite runs it, and alone with --test-attach-parent-destroyed <name|all> (no window).
//
// An embedded host calls the application's requestPreparation at once from a direct call, and the application may destroy
// controls there. The control being attached is not yet among its parent's children, so it outlives the parent. What the tests
// prove is seen under the sanitizer: no use after free; the calls also have to return null.
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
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

    explicit Scene(GraphicsFixture& gpu)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "attach parent destroyed graphics");
        DxUi::EmbeddedCallbacks callbacks{};
        callbacks.requestPreparation = &Scene::Request;
        callbacks.context            = this;
        Hr(view.Attach(std::move(graphics), StoppedTestClock(callbacks)), "attach parent destroyed attach");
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
        const std::unique_ptr<DxUi::Control> taken = root->TakeChild(0u);
        dropped                                    = taken != nullptr;
    }
    static void Request(void* context) noexcept
    {
        auto& self = *static_cast<Scene*>(context);
        self.asked = true;
        if (! self.armed || self.preparing)
            return;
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
    // Runs `attach` with the application destroying the branch; returns whether it did. The view then goes on.
    bool Run(const std::function<bool()>& attach, bool& returnedNull)
    {
        Settle();
        armed        = true;
        returnedNull = attach();
        armed        = false;
        static_cast<void>(root->CompactChildren());
        Settle();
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

inline const std::pair<std::wstring_view, void (*)(GraphicsFixture&)> kTests[]{
    {L"TestAddChildLetsTheApplicationDestroyTheParent", &TestAddChildLetsTheApplicationDestroyTheParent},
    {L"TestAttachedSubtreeCallbackDestroysTheParent", &TestAttachedSubtreeCallbackDestroysTheParent},
    {L"TestOtherAttachesLetTheApplicationDestroyTheParent", &TestOtherAttachesLetTheApplicationDestroyTheParent},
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
