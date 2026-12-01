#include "Controls.Tests.PreparationPassInvalidations.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "GraphicsFixture.h"
#include "Support/LayoutScopes.Tests.Hooks.h"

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

// A measure invalidation raised during a preparation pass is never lost (Specs/UI/UI_ControlsAndLayout.md, "Layout invalidation
// scopes", and the preparation pass of "Intrinsic layout"). A callback of the pass (here an application control's content
// preparation) sets the text of a Label in a branch the walk has already left, below a root that is no intrinsic owner (a plain
// Panel whose rows the application places): the host takes another turn and lays it out. A Label in a branch the walk reaches
// later is laid out in the same pass, and one in a hidden branch needs no layout: neither adds a turn. The same with layout
// scopes on and off (Detail::SetLayoutScopePruningForTest), on the embedded and the window host. The pass that left the Label
// at its old width (30.8 DIP wide against 232.8, or 34.6 high against 17.3 in a 390-wide row) reported nothing more to prepare.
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

#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
// One host, embedded (a WARP view) or a window host; a turn is an embedded Prepare or a window host's frame. Owner: DxUi
// maintainers; review: 2027-01-31.
class Host
{
public:
    explicit Host(bool window)
    {
        if (window)
            _window = std::make_unique<AttachedHostWindow>(WindowHost::PresentationMode::HwndSwapChain, true);
        else
        {
            RequireSucceeded(_graphics.Create(), "preparation pass WARP fixture");
            RequireSucceeded(GraphicsDevice::Create(_graphics.device.get(), _device), "preparation pass graphics pool");
            RequireSucceeded(_view.Attach(_device, StoppedTestClock()), "preparation pass embedded attach");
        }
    }
    ~Host()
    {
        Controls().SetRoot(nullptr);
    }
    [[nodiscard]] ControlHost& Controls() noexcept
    {
        return _window ? static_cast<ControlHost&>(_window->Host()) : _view.Controls();
    }
    void Start()
    {
        if (_window)
            Require(PrepareNativeContentForTests(_window->Host()), "preparation pass window first preparation");
    }
    void Turn()
    {
        if (_window)
            Require(_window->Host().RenderInitialFrameForShow(), "preparation pass window frame");
        else
            RequireSucceeded(_view.Prepare(800u, 600u, 96.0f), "preparation pass prepare");
    }
    // Embedded: turns until the view asks for nothing more, at most `limit`. Window: `limit` frames (a window host asks for its
    // frames through its own schedule, which a hidden test window does not run).
    int Settle(int limit)
    {
        for (int turn = 0; turn < limit; ++turn)
        {
            Turn();
            if (! _window && ! _view.NeedsPreparation())
                return turn + 1;
        }
        return limit;
    }

private:
    GraphicsFixture _graphics;
    std::shared_ptr<GraphicsDevice> _device;
    EmbeddedHost _view;
    std::unique_ptr<AttachedHostWindow> _window;
};

// An application control whose content preparation, once armed, runs `onFire`; with `everyTurn` it asks for its content
// preparation again from `onFire`'s consequences (see the loop scene).
class Assigner final : public Control
{
public:
    std::function<void()> onFire;
    bool armed = false;
    Assigner()
    {
        EnableContentPreparation();
    }
    void Arm() noexcept
    {
        armed = true;
        RequestContentPreparation(true);
    }
    void Paint(ControlHost&) const override
    {
    }

protected:
    [[nodiscard]] HRESULT PrepareContent(ControlHost&) noexcept override
    {
        if (armed && onFire)
        {
            armed           = false;
            const auto call = onFire;
            call();
        }
        return S_OK;
    }
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext&, const LayoutConstraints&, DesiredSize& result) const override
    {
        result.sizeDip = D2D1::SizeF(30.0f, 10.0f);
        return S_OK;
    }
};

// A control whose size callback runs `onMoved` (it sits after a Label in a row, so it moves when the Label's width changes).
class Follower final : public Control
{
public:
    std::function<void()> onMoved;
    void Paint(ControlHost&) const override
    {
    }

protected:
    void OnBoundsChanged() noexcept override
    {
        Control::OnBoundsChanged();
        if (onMoved)
            onMoved();
    }
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext&, const LayoutConstraints&, DesiredSize& result) const override
    {
        result.sizeDip = D2D1::SizeF(20.0f, 10.0f);
        return S_OK;
    }
};
#pragma warning(pop)

enum class Shape : uint8_t
{
    EarlierWithBranchAfter, // the Label's row, then the assigning row, then a third row
    EarlierLast,            // the Label's row, then the assigning row, last
    Later,                  // the assigning row, then the Label's row
    Hidden,                 // the assigning row, then the Label's row, hidden
    ManyAround,             // 80 Labels in rows before and after the assigning row
    Count
};
constexpr std::array<const char*, static_cast<size_t>(Shape::Count)> kShapeNames{
    "earlier branch, a branch after", "earlier branch, nothing after", "later branch", "hidden branch", "80 Labels around the assigning row"};

struct ShapeOutcome
{
    int turns = 0;
    std::vector<D2D1_RECT_F> labels;
};

// The scene under a plain Panel root, each row a horizontal FlexPanel the application places, each Label beside a Button so its
// width shows. `fresh`: the Labels hold the longer text from the start and nothing is armed (the reference).
[[nodiscard]] ShapeOutcome RunShape(Shape shape, bool window, bool scoped, bool fresh)
{
    ShapeOutcome outcome;
    WithScopes(scoped,
               [&]
    {
        Host host(window);
        auto root         = std::make_unique<Panel>();
        float top         = 0.0f;
        const auto addRow = [&]
        {
            auto* row = root->AddChild<FlexPanel>();
            static_cast<void>(row->SetOrientation(StackOrientation::Horizontal));
            row->SetBounds(D2D1::RectF(0.0f, top, 390.0f, top + 40.0f));
            top += 44.0f;
            return row;
        };
        std::vector<Label*> labels;
        const auto addLabelRow = [&]
        {
            FlexPanel* row = addRow();
            labels.push_back(row->AddChild<Label>(fresh ? kLonger : L"Short"));
            row->AddChild<Button>(L"Beside");
            return row;
        };
        Assigner* assigner = nullptr;
        switch (shape)
        {
            case Shape::EarlierWithBranchAfter:
                addLabelRow();
                assigner = addRow()->AddChild<Assigner>();
                addRow()->AddChild<Label>(L"Below");
                break;
            case Shape::EarlierLast:
                addLabelRow();
                assigner = addRow()->AddChild<Assigner>();
                break;
            case Shape::Later:
                assigner = addRow()->AddChild<Assigner>();
                addLabelRow();
                break;
            case Shape::Hidden:
                assigner = addRow()->AddChild<Assigner>();
                addLabelRow()->SetVisible(false);
                break;
            case Shape::ManyAround:
                for (int index = 0; index < 40; ++index)
                    addLabelRow();
                assigner = addRow()->AddChild<Assigner>();
                for (int index = 0; index < 40; ++index)
                    addLabelRow();
                break;
            case Shape::Count: break;
        }
        assigner->onFire = [labels]
        {
            for (Label* label : labels)
                label->SetText(kLonger);
        };
        host.Controls().SetRoot(std::move(root));
        host.Start();
        static_cast<void>(host.Settle(4));
        if (! fresh)
        {
            assigner->Arm();
            outcome.turns = host.Settle(window ? 4 : 16);
        }
        for (const Label* label : labels)
            outcome.labels.push_back(label->GetBounds());
    });
    return outcome;
}

void TestInvalidationDuringAPassIntoALeftBranchIsLaidOut()
{
    // The embedded turns both passes take: another only where the walk had left the Label's branch.
    constexpr std::array<int, static_cast<size_t>(Shape::Count)> kExpectedTurns{2, 2, 1, 1, 2};
    uint64_t failing = 0u;
    for (size_t index = 0u; index < static_cast<size_t>(Shape::Count); ++index)
        for (const bool window : {false, true})
        {
            const auto shape         = static_cast<Shape>(index);
            const ShapeOutcome fresh = RunShape(shape, window, true, true);
            for (const bool scoped : {true, false})
            {
                const ShapeOutcome run = RunShape(shape, window, scoped, false);
                bool right             = run.labels.size() == fresh.labels.size();
                for (size_t label = 0u; right && label < run.labels.size(); ++label)
                    right = SameRect(run.labels[label], fresh.labels[label]);
                const bool turnsRight = window || run.turns == kExpectedTurns[index];
                PrintLine(std::format("    [preparation pass] {} ({} host, layout scopes {}): first Label {} (fresh {}){}{}\n",
                                      kShapeNames[index],
                                      window ? "window" : "embedded",
                                      scoped ? "on" : "off",
                                      RectText(run.labels.front()),
                                      RectText(fresh.labels.front()),
                                      window ? std::string{} : std::format(", {} turns (expected {})", run.turns, kExpectedTurns[index]),
                                      right && turnsRight ? "" : " FAILS"));
                failing += right && turnsRight ? 0u : 1u;
            }
        }
    Require(failing == 0u, "an invalidation raised during a pass is laid out, in another turn only where the walk had left its branch");
}

// A callback that assigns a different text on every turn: the assigning control's content preparation sets the Label in the row
// the walk has left, and a control after that Label asks for that preparation again whenever the Label's new width moves it.
// The host never goes idle, as under a FlexPanel root (whose own pending layout already asked for every turn): both end at the
// turn limit of the caller, not in an endless loop inside one turn, with the same count, scopes on and off.
[[nodiscard]] int RunEveryTurn(bool plainRoot, bool scoped, uint64_t& assignments)
{
    int turns = 0;
    WithScopes(scoped,
               [&]
    {
        Host host(false);
        std::unique_ptr<Panel> root;
        if (plainRoot)
            root = std::make_unique<Panel>();
        else
            root = std::make_unique<FlexPanel>();
        auto* first = root->AddChild<FlexPanel>();
        static_cast<void>(first->SetOrientation(StackOrientation::Horizontal));
        auto* second = root->AddChild<FlexPanel>();
        if (plainRoot)
        {
            first->SetBounds(D2D1::RectF(0.0f, 0.0f, 600.0f, 40.0f));
            second->SetBounds(D2D1::RectF(0.0f, 44.0f, 600.0f, 84.0f));
        }
        auto* label      = first->AddChild<Label>(L"Short");
        auto* follower   = first->AddChild<Follower>();
        auto* assigner   = second->AddChild<Assigner>();
        uint64_t count   = 0u;
        assigner->onFire = [label, &count]
        {
            ++count;
            label->SetText(count % 2u ? kLonger : L"Short");
        };
        host.Controls().SetRoot(std::move(root));
        static_cast<void>(host.Settle(4));
        follower->onMoved = [assigner] { assigner->Arm(); };
        assigner->Arm();
        turns             = host.Settle(16);
        assignments       = count;
        follower->onMoved = nullptr;
    });
    return turns;
}

void TestCallbackAssigningOnEveryTurnEndsAtTheTurnLimit()
{
    std::array<int, 4> turns{};
    std::array<uint64_t, 4> assignments{};
    size_t at = 0u;
    for (const bool plainRoot : {true, false})
        for (const bool scoped : {true, false})
        {
            turns[at] = RunEveryTurn(plainRoot, scoped, assignments[at]);
            PrintLine(std::format("    [preparation pass] a callback assigning on every turn ({} root, layout scopes {}): {} turns, {} assignments\n",
                                  plainRoot ? "plain" : "FlexPanel",
                                  scoped ? "on" : "off",
                                  turns[at],
                                  assignments[at]));
            ++at;
        }
    Require(std::ranges::all_of(turns, [](int value) { return value == 16; }), "every scene ends at the caller's turn limit");
    Require(assignments[0] == assignments[2] && assignments[1] == assignments[3], "a plain root assigns as often as a FlexPanel root");
}
} // namespace

void RunPreparationPassInvalidationTests()
{
    DXUI_RUN_TEST(TestInvalidationDuringAPassIntoALeftBranchIsLaidOut);
    DXUI_RUN_TEST(TestCallbackAssigningOnEveryTurnEndsAtTheTurnLimit);
}
