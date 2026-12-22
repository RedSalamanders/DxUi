#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.PerformanceFixtures.h"
#include "Controls.Tests.RegionFrameProbe.h"
#include "Support.Tests.FatalChildren.h"
#include "Support/WorkCounters.h"

#include <atomic>
#include <clocale>
#include <cmath>
#include <fstream>
#include <functional>
#include <iterator>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{

void TestTreeFramelessOutlinePreservesModelAndKeyboardExpansion()
{
    using namespace DxUi;
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0, 0, 220, 140));
    MutableTreeModel model;
    model.SetVisibleItems(
        {TreeItemData{.id = 10, .text = L"Chapter", .hasChildren = true, .expanded = false}, TreeItemData{.id = 20, .text = L"Next chapter"}});
    RecordingTreeDelegate delegate;
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);
    host.SetRoot(std::move(root));
    const auto ordinary = tree->GetItemLayoutMetrics(host, 0);
    tree->SetAppearance({.drawBackground = false, .drawBorder = false, .showExpanders = false});
    const auto outline = tree->GetItemLayoutMetrics(host, 0);
    Require(ordinary.hasExpander && ! outline.hasExpander && outline.textRect.left < ordinary.textRect.left,
            "a frameless outline removes the disclosure lane without changing the model");
    tree->SetSelectedItemId(10);
    Require(tree->OnKeyDown(host, VK_RIGHT, 0) && tree->GetSelectedItemId() == 10,
            "keyboard expansion still reaches the shared tree model when the decorative expander is hidden");
    TreeItemData retained;
    model.GetVisibleItem(0, retained);
    Require(retained.id == 10 && retained.hasChildren, "presentation never flattens hierarchical model semantics");
    tree->SetAppearance({.drawBackground = false, .drawBorder = false, .reserveExpanderSpace = true});
    const auto leaf   = tree->GetItemLayoutMetrics(host, 1);
    const auto parent = tree->GetItemLayoutMetrics(host, 0);
    Require(leaf.textRect.left == parent.textRect.left, "file-tree leaves align with parent labels by reserving the expander lane");
    const auto expandedEdge      = D2D1::Point2F(parent.expanderRect.right - 1.f, (parent.expanderRect.top + parent.expanderRect.bottom) * .5f);
    const size_t previousToggles = delegate.toggleCount;
    Require(tree->OnMouseDown(host, expandedEdge, false, 0) && delegate.toggleCount == previousToggles + 1u,
            "the full painted expander lane is clickable when reservation widens it");
    tree->OnMouseUp(host, expandedEdge, false, 0);
    tree->SetAppearance({.drawBackground = false, .drawBorder = false, .showExpanders = false, .reserveExpanderSpace = true});
    Require(tree->OnMouseDown(host, expandedEdge, false, 0) && delegate.toggleCount == previousToggles + 1u,
            "a reserved but hidden expander lane selects the row without expanding it");
    tree->OnMouseUp(host, expandedEdge, false, 0);
    auto appearance               = tree->GetAppearance();
    appearance.neutralDecorations = true;
    tree->SetAppearance(appearance);
    TreeDebugRowVisualState visual;
    auto theme = MakeDefaultThemePalette(true);
    Require(tree->DebugGetRowVisualState(theme, 1, false, visual) && visual.iconArgb == PackColorForTest(theme.subduedText),
            "quiet file-tree decorations use subdued ink outside selection");
}

void TestTreeTypographyOverrideValidatesAtomically()
{
    using namespace DxUi;
    Tree tree;
    Require(! tree.GetTypographyOverride(), "tree typography is unchanged by default");
    const Tree::TypographyOverride wanted{13.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_WEIGHT_SEMI_BOLD};
    Require(tree.SetTypographyOverride(wanted) == S_OK, "tree accepts bounded row typography");
    Require(tree.GetTypographyOverride() == wanted, "tree returns its row typography override");
    Require(tree.SetTypographyOverride(wanted) == S_FALSE, "same tree typography setting is idempotent");
    auto sameBucket = wanted;
    sameBucket.fontSizeDip += 0.003f;
    Require(tree.SetTypographyOverride(sameBucket) == S_FALSE, "tree normalizes sizes to the documented 1/64-DIP step");
    auto invalid              = wanted;
    invalid.currentFontWeight = static_cast<DWRITE_FONT_WEIGHT>(901);
    Require(tree.SetTypographyOverride(invalid) == E_INVALIDARG, "tree rejects invalid selected-row weight");
    Require(tree.GetTypographyOverride() == wanted, "invalid tree typography leaves the prior value unchanged");
    Require(tree.SetTypographyOverride(std::nullopt) == S_OK, "tree clears its optional typography override");
}

class ReentrantTreeModel final : public DxUi::ITreeModel
{
public:
    explicit ReentrantTreeModel(std::vector<DxUi::TreeItemData> items) : _items(std::move(items))
    {
    }

    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return _items.size();
    }

    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& outItem) const override
    {
        outItem = _items.at(visibleIndex);
        ++itemReads;
        if (onItemRead)
        {
            auto callback = std::move(onItemRead);
            callback();
        }
    }

    mutable size_t itemReads = 0u;
    mutable std::function<void()> onItemRead;

private:
    std::vector<DxUi::TreeItemData> _items;
};

void TestTreeLocalizedEmptyStateRepaintsWithoutSelectionChange()
{
    using namespace DxUi;
    AttachedHostWindow window;
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0, 0, 300, 140));
    window.Host().SetRoot(std::move(root));
    WindowHostBitmapCapture english;
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages();
    Require(window.Host().DebugCaptureBitmap(english), "capture default empty Tree");
    std::wstring translation = L"Aucune donnée";
    tree->SetEmptyStateText(translation);
    translation.clear();
    WindowHostBitmapCapture french;
    Require(window.Host().DebugCaptureBitmap(french), "capture translated empty Tree");
    Require(tree->GetEmptyStateText() == L"Aucune donnée", "Tree owns its translated empty-state text");
    Require(CompareWindowHostBitmapCapturesForTest(french, english).differingPixels > 10, "empty-state translation reaches Tree painting");
    Require(! tree->GetSelectedItemId().has_value(), "language change does not synthesize a Tree selection");
    tree->SetEmptyStateText({});
    WindowHostBitmapCapture restored;
    Require(window.Host().DebugCaptureBitmap(restored), "capture restored default empty Tree");
    Require(tree->GetEmptyStateText() == L"No data" && CompareWindowHostBitmapCapturesForTest(restored, english).differingPixels == 0,
            "clearing the override restores default Tree text and layout");
}

void TestTreePointerSelectionNotifiesDelegate()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 120.0f));

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 10u, .text = L"General"},
        TreeItemData{.id = 20u, .text = L"Viewers"},
        TreeItemData{.id = 30u, .text = L"Themes"},
    });

    RecordingTreeDelegate delegate;
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(60, 44), handled));
    Require(handled, "tree pointer row selection is handled");

    handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(60, 44), handled));

    Require(tree->GetSelectedItemId().has_value(), "tree pointer selection produces a selected item");
    Require(tree->GetSelectedItemId().value() == 20u, "tree pointer selection targets the clicked row");
    Require(delegate.selectionChangedCount == 1u, "tree pointer selection notifies the delegate");
    Require(delegate.lastSelectedItemId == 20u, "tree selection delegate receives the clicked item id");
    Require(host.GetFocusControl() == tree, "tree pointer selection focuses the tree");
}

void TestTreeExpanderClickRequestsToggle()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 120.0f));

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"Plugins", .hasChildren = true, .expanded = false},
    });

    RecordingTreeDelegate delegate;
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(14, 16), handled));
    Require(handled, "tree expander click is handled");

    Require(tree->GetSelectedItemId().has_value(), "tree expander click selects the parent item");
    Require(tree->GetSelectedItemId().value() == 1u, "tree expander click keeps the parent selected");
    Require(delegate.selectionChangedCount == 1u, "tree expander click notifies selection");
    Require(delegate.toggleCount == 1u, "tree expander click requests expansion toggle");
    Require(delegate.lastToggledItemId == 1u, "tree expander click toggles the clicked item");
    Require(delegate.lastExpandedState, "tree expander click requests expansion");
}

void TestTreeExpanderReResolvesStableItemAfterSelectionReorder()
{
    using namespace DxUi;

    class ReorderingDelegate final : public ITreeDelegate
    {
    public:
        explicit ReorderingDelegate(MutableTreeModel& model) noexcept : _model(model)
        {
        }

        ReorderingDelegate(const ReorderingDelegate&)            = delete;
        ReorderingDelegate(ReorderingDelegate&&)                 = delete;
        ReorderingDelegate& operator=(const ReorderingDelegate&) = delete;
        ReorderingDelegate& operator=(ReorderingDelegate&&)      = delete;

        void OnTreeSelectionChanged(uint64_t itemId) override
        {
            selectedItemId = itemId;
            _model.SetVisibleItems({
                TreeItemData{.id = 2u, .text = L"Second", .hasChildren = true, .expanded = false},
                TreeItemData{.id = 1u, .text = L"First", .hasChildren = true, .expanded = false},
            });
        }

        void OnTreeToggleExpanded(uint64_t itemId, bool) override
        {
            toggledItemId = itemId;
        }

        uint64_t selectedItemId = 0u;
        uint64_t toggledItemId  = 0u;

    private:
        MutableTreeModel& _model;
    };

    WindowHost host;

    EnableMotionForTest(host);
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 120.0f));

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"First", .hasChildren = true, .expanded = false},
        TreeItemData{.id = 2u, .text = L"Second", .hasChildren = true, .expanded = false},
    });
    ReorderingDelegate delegate(model);
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(14, 16), handled));

    Require(handled, "tree expander click remains handled when selection reorders visible rows");
    Require(delegate.selectedItemId == 1u, "tree selection delegate receives the originally hit stable item id");
    Require(delegate.toggledItemId == 1u, "tree expander re-resolves the originally hit item instead of reusing its old row index");
}

void TestTreeSelectionDelegateCanReplaceRootSafely()
{
    using namespace DxUi;

    class RootReplacingDelegate final : public ITreeDelegate
    {
    public:
        explicit RootReplacingDelegate(WindowHost& host) noexcept : _host(host)
        {
        }

        RootReplacingDelegate(const RootReplacingDelegate&)            = delete;
        RootReplacingDelegate(RootReplacingDelegate&&)                 = delete;
        RootReplacingDelegate& operator=(const RootReplacingDelegate&) = delete;
        RootReplacingDelegate& operator=(RootReplacingDelegate&&)      = delete;

        void OnTreeSelectionChanged(uint64_t itemId) override
        {
            selectedItemId = itemId;
            _host.SetRoot(std::make_unique<Panel>());
        }

        uint64_t selectedItemId = 0u;

    private:
        WindowHost& _host;
    };

    WindowHost host;

    EnableMotionForTest(host);
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 120.0f));

    MutableTreeModel model;
    model.SetVisibleItems({TreeItemData{.id = 10u, .text = L"General"}});
    RootReplacingDelegate delegate(host);
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(60, 16), handled));

    Require(handled, "tree pointer selection remains handled when its delegate replaces the root");
    Require(delegate.selectedItemId == 10u, "tree selection delegate receives the stable item id before replacing the root");
    Require(host.GetRoot() != nullptr, "tree selection delegate can replace the root without post-dispatch access");
}

void TestTreePaintStopsAfterModelGetterReplacesRoot()
{
    using namespace DxUi;
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 120.0f));
    ReentrantTreeModel model({TreeItemData{.id = 1u, .text = L"First"}, TreeItemData{.id = 2u, .text = L"Second"}});
    tree->SetModel(&model);
    host.SetRoot(std::move(root));
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(*tree);
    model.onItemRead                  = [&host] { host.SetRoot(std::make_unique<Panel>()); };

    tree->Paint(host);

    Require(lifetime.expired(), "the model getter replaced and retired the painted Tree");
    Require(model.itemReads == 1u, "painting stops immediately after its row getter replaces the root");
    Require(host.GetRoot() != nullptr, "the replacement root remains installed");
}

void TestTreeSelectionAndReconciliationStopAfterModelGetterReplacesModel()
{
    using namespace DxUi;
    const std::vector<TreeItemData> twoItems{TreeItemData{.id = 1u, .text = L"First"}, TreeItemData{.id = 2u, .text = L"Second"}};
    {
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* tree = root->AddChild<Tree>();
        ReentrantTreeModel model(twoItems);
        ReentrantTreeModel replacement(twoItems);
        RecordingTreeDelegate delegate;
        tree->SetModel(&model);
        tree->SetDelegate(&delegate);
        host.SetRoot(std::move(root));
        model.onItemRead = [tree, &replacement] { tree->SetModel(&replacement); };

        Require(! tree->RequestSelectVisibleItem(1u), "selection aborts when its row getter replaces the model");
        Require(tree->GetModel() == &replacement, "the replacement model remains current");
        Require(tree->GetSelectedItemIds().empty() && delegate.callOrder.empty(), "the interrupted selection commits no stale state or callbacks");
    }
    {
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* tree = root->AddChild<Tree>();
        ReentrantTreeModel model(twoItems);
        ReentrantTreeModel replacement({TreeItemData{.id = 1u, .text = L"First"}});
        RecordingTreeDelegate delegate;
        tree->SetModel(&model);
        tree->SetDelegate(&delegate);
        tree->SetMultiSelectEnabled(true);
        host.SetRoot(std::move(root));
        tree->SetSelectedItemIds(std::vector<uint64_t>{1u, 2u});
        delegate.callOrder.clear();
        delegate.selectionChangedCount    = 0u;
        delegate.selectionSetChangedCount = 0u;
        model.onItemRead                  = [tree, &replacement] { tree->SetModel(&replacement); };

        tree->NotifyDataChanged();

        Require(tree->GetModel() == &replacement, "reconciliation keeps the model installed by its getter");
        Require(tree->GetSelectedItemIds() == std::vector<uint64_t>{1u}, "the nested replacement reconciliation prunes only the missing selection");
        Require(delegate.selectionChangedCount == 1u && delegate.selectionSetChangedCount == 1u,
                "the interrupted old-model reconciliation does not emit a second stale notification");
    }
    {
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* tree = root->AddChild<Tree>();
        ReentrantTreeModel model(twoItems);
        ReentrantTreeModel replacement(twoItems);
        tree->SetModel(&model);
        host.SetRoot(std::move(root));
        model.onItemRead = [tree, &model, &replacement]
        {
            tree->SetModel(&replacement);
            tree->SetModel(&model);
        };

        Require(! tree->RequestSelectVisibleItem(1u), "a model getter that replaces and restores its pointer still interrupts the outer query");
        Require(tree->GetModel() == &model && tree->GetSelectedItemIds().empty(), "the revision guard catches an A-to-B-to-A model reentrancy");
    }
}

void TestTreeSelectionDelegateReplacingModelStopsOuterNotifications()
{
    using namespace DxUi;
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: repository maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4626 5027)
    class ReplacingDelegate final : public ITreeDelegate
    {
    public:
        ReplacingDelegate(Tree& tree, ITreeModel& replacement) : _tree(tree), _replacement(replacement)
        {
        }
        void OnTreeSelectionChanged(uint64_t) override
        {
            ++primaryCalls;
            _tree.SetModel(&_replacement);
        }
        void OnTreeSelectionSetChanged(std::span<const uint64_t>) override
        {
            ++setCalls;
        }
        void OnTreeFocusedItemChanged(Tree&, std::optional<uint64_t>) override
        {
            ++focusCalls;
        }
        size_t primaryCalls = 0u;
        size_t setCalls     = 0u;
        size_t focusCalls   = 0u;

    private:
        Tree& _tree;
        ITreeModel& _replacement;
    };
#pragma warning(pop)

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    ReentrantTreeModel model({TreeItemData{.id = 1u, .text = L"First"}});
    ReentrantTreeModel replacement({TreeItemData{.id = 1u, .text = L"First"}});
    ReplacingDelegate delegate(*tree, replacement);
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);
    host.SetRoot(std::move(root));

    Require(! tree->RequestSelectVisibleItem(0u), "selection reports interruption after its delegate replaces the model");
    Require(tree->GetModel() == &replacement && tree->GetSelectedItemId() == 1u, "the completed selection and replacement model remain coherent");
    Require(delegate.primaryCalls == 1u && delegate.setCalls == 0u && delegate.focusCalls == 0u,
            "no outer stale set or focus notification follows the delegate's model replacement");
}

// Keep fatal callback symbols distinct under Release ICF and LTCG.
static std::atomic<unsigned> controlFatalOriginMarker{};
[[noreturn]] __declspec(noinline) void TreeSelectionGetterThrowOrigin(const std::runtime_error& error)
{
    controlFatalOriginMarker.store(213u, std::memory_order_relaxed);
    throw error;
}
void TreeSelectionGetterFixture(unsigned fatalScenario)
{
    using namespace DxUi;
    ReentrantTreeModel model({TreeItemData{.id = 1u, .text = L"First"}, TreeItemData{.id = 2u, .text = L"Second"}});
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetModel(&model);
    tree->SetMultiSelectEnabled(true);
    host.SetRoot(std::move(root));
    Require(tree->RequestAddVisibleItemToSelection(0u), "select the first row before reconciliation failure");
    Require(tree->RequestAddVisibleItemToSelection(1u), "select the second row before reconciliation failure");
    const auto selection = tree->GetSelectedItemIds();
    const std::array<uint64_t, 1> replacementSelection{1u};
    if (fatalScenario != 0u)
    {
        model.onItemRead = []
        {
            const std::runtime_error error("injected tree selection read failure");
            TreeSelectionGetterThrowOrigin(error);
        };
        if (fatalScenario == 1u)
            tree->SetSelectedItemIds(replacementSelection);
        else
            tree->NotifyDataChanged();
        return;
    }
    Require(DxUiFailureTests::ExpectFatalChild(L"tree-selection-getter-throw"), "selection getter exception terminates its owned child");
    Require(DxUiFailureTests::ExpectFatalChild(L"tree-refresh-getter-throw"), "refresh getter exception terminates its owned child");
    tree->SetSelectedItemIds(replacementSelection);
    Require(tree->GetSelectedItemIds() == std::vector<uint64_t>{1u}, "healthy selection replacement publishes the requested set");
    tree->NotifyDataChanged();
    Require(tree->GetSelectedItemIds() == std::vector<uint64_t>{1u} && selection.size() == 2u, "healthy reconciliation preserves the selected row");
}
void TestTreeFailedReconciliationPreservesSelection()
{
    TreeSelectionGetterFixture(0u);
}

void TestTreeKeyboardRightAndLeftHandleExpansionAndParentTraversal()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 120.0f));

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"Plugins", .hasChildren = true, .expanded = false},
        TreeItemData{.id = 3u, .text = L"Themes"},
    });

    RecordingTreeDelegate delegate;
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
    host.SetFocusControl(tree);
    tree->SetSelectedItemId(1u);

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_KEYDOWN, VK_RIGHT, 0, handled));
    Require(handled, "tree right key is handled on a collapsed parent");
    Require(delegate.toggleCount == 1u, "tree right key requests expansion on a collapsed parent");
    Require(delegate.lastToggledItemId == 1u, "tree right key toggles the selected parent item");
    Require(delegate.lastExpandedState, "tree right key requests the expanded state");

    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"Plugins", .hasChildren = true, .expanded = true},
        TreeItemData{.id = 2u, .parentId = 1u, .text = L"ViewerSqlite", .depth = 1u},
        TreeItemData{.id = 3u, .text = L"Themes"},
    });
    tree->NotifyDataChanged();

    handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_KEYDOWN, VK_RIGHT, 0, handled));
    Require(handled, "tree right key is handled on an expanded parent");
    Require(tree->GetSelectedItemId().has_value(), "tree expanded-parent right key keeps a selection");
    Require(tree->GetSelectedItemId().value() == 2u, "tree right key on an expanded parent selects the first child");

    handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_KEYDOWN, VK_LEFT, 0, handled));
    Require(handled, "tree left key is handled on a child item");
    Require(tree->GetSelectedItemId().has_value(), "tree left key on a child keeps a selection");
    Require(tree->GetSelectedItemId().value() == 1u, "tree left key on a child selects the parent");

    handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_KEYDOWN, VK_LEFT, 0, handled));
    Require(handled, "tree left key is handled on an expanded parent");
    Require(delegate.toggleCount == 2u, "tree left key requests collapse on an expanded parent");
    Require(delegate.lastToggledItemId == 1u, "tree left key collapses the selected parent item");
    Require(! delegate.lastExpandedState, "tree left key requests the collapsed state");
}

void TestTreeTypeaheadSelectsVisibleMatch()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 120.0f));

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"Alpha"},
        TreeItemData{.id = 2u, .text = L"Beta"},
        TreeItemData{.id = 3u, .text = L"Gamma"},
    });

    RecordingTreeDelegate delegate;
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
    host.SetFocusControl(tree);
    tree->SetSelectedItemId(1u);

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_CHAR, static_cast<WPARAM>(L'g'), 0, handled));
    Require(handled, "tree typeahead character is handled");
    Require(tree->GetSelectedItemId().has_value(), "tree typeahead keeps a selected item");
    Require(tree->GetSelectedItemId().value() == 3u, "tree typeahead selects the matching visible item");
    Require(delegate.selectionChangedCount == 1u, "tree typeahead notifies selection change");
    Require(delegate.lastSelectedItemId == 3u, "tree typeahead delegate receives the matched item id");
}

void TestTreeTypeaheadFallsBackToSingleCharacterAfterPrefixMiss()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 120.0f));

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"Alpha"},
        TreeItemData{.id = 2u, .text = L"Beta"},
        TreeItemData{.id = 3u, .text = L"Gamma"},
    });

    RecordingTreeDelegate delegate;
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
    host.SetFocusControl(tree);
    tree->SetSelectedItemId(1u);

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_CHAR, static_cast<WPARAM>(L'b'), 0, handled));
    Require(handled, "tree typeahead handles the first prefix character");
    Require(tree->GetSelectedItemId() && tree->GetSelectedItemId().value() == 2u, "tree typeahead selects the first prefix match");

    handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_CHAR, static_cast<WPARAM>(L'g'), 0, handled));
    Require(handled, "tree typeahead falls back to the last character when the accumulated prefix misses");
    Require(tree->GetSelectedItemId() && tree->GetSelectedItemId().value() == 3u, "tree typeahead fallback selects the single-character match");
    Require(delegate.selectionChangedCount == 2u, "tree typeahead fallback notifies only real selection changes");
    Require(delegate.lastSelectedItemId == 3u, "tree typeahead fallback reports the matched item id");
}

void TestTypeaheadUsesInvariantCaseMappingUnderTurkishLocale()
{
    using namespace DxUi;

    const wchar_t* currentLocale      = _wsetlocale(LC_CTYPE, nullptr);
    const std::wstring originalLocale = currentLocale ? currentLocale : L"";
    const auto restoreLocale =
        wil::scope_exit([&]() noexcept { static_cast<void>(_wsetlocale(LC_CTYPE, originalLocale.empty() ? nullptr : originalLocale.c_str())); });

    const wchar_t* turkishLocale = _wsetlocale(LC_CTYPE, L"Turkish_Turkey.1254");
    if (! turkishLocale)
    {
        turkishLocale = _wsetlocale(LC_CTYPE, L"tr-TR");
    }
    if (! turkishLocale)
    {
        turkishLocale = _wsetlocale(LC_CTYPE, L"tr_TR");
    }

    Require(StartsWithInsensitive(L"Index", L"i"), "typeahead prefix matching stays case-insensitive for ASCII prefixes");
    if (turkishLocale)
    {
        Require(StartsWithInsensitive(L"Index", L"i"), "typeahead prefix matching stays invariant under Turkish locale rules");
    }
}

void TestTreeDoubleClickInvokesLeafItem()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 120.0f));

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"General"},
        TreeItemData{.id = 2u, .text = L"Viewers", .badgeText = L"Beta", .badgeTone = AdornmentTone::Warning},
    });

    RecordingTreeDelegate delegate;
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDBLCLK, 0, MAKELPARAM(60, 44), handled));
    Require(handled, "tree double-click is handled");
    Require(delegate.invokedCount == 1u, "tree double-click invokes a leaf item exactly once");
    Require(delegate.lastInvokedItemId == 2u, "tree double-click invokes the clicked leaf item");
}

void TestTreePageDownAdvancesByVisibleRows()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    Tree tree;
    tree.SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 116.0f));

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"One"},
        TreeItemData{.id = 2u, .text = L"Two"},
        TreeItemData{.id = 3u, .text = L"Three"},
        TreeItemData{.id = 4u, .text = L"Four"},
        TreeItemData{.id = 5u, .text = L"Five"},
        TreeItemData{.id = 6u, .text = L"Six"},
        TreeItemData{.id = 7u, .text = L"Seven"},
    });

    tree.SetModel(&model);
    tree.SetSelectedItemId(1u);

    Require(tree.OnKeyDown(host, VK_NEXT, 0), "tree page down is handled");
    Require(tree.GetSelectedItemId().has_value(), "tree page down keeps a selected item");
    Require(tree.GetSelectedItemId().value() == 5u, "tree page down advances by the visible row count");
}

void TestTreePageUpRetreatsByVisibleRows()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    Tree tree;
    tree.SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 116.0f));

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"One"},
        TreeItemData{.id = 2u, .text = L"Two"},
        TreeItemData{.id = 3u, .text = L"Three"},
        TreeItemData{.id = 4u, .text = L"Four"},
        TreeItemData{.id = 5u, .text = L"Five"},
        TreeItemData{.id = 6u, .text = L"Six"},
        TreeItemData{.id = 7u, .text = L"Seven"},
    });

    tree.SetModel(&model);
    tree.SetSelectedItemId(7u);

    Require(tree.OnKeyDown(host, VK_PRIOR, 0), "tree page up is handled");
    Require(tree.GetSelectedItemId().has_value(), "tree page up keeps a selected item");
    Require(tree.GetSelectedItemId().value() == 3u, "tree page up retreats by the visible row count");
}

void TestTreeHomeAndEndNavigateToBoundaries()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    Tree tree;
    tree.SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 116.0f));

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"One"},
        TreeItemData{.id = 2u, .text = L"Two"},
        TreeItemData{.id = 3u, .text = L"Three"},
        TreeItemData{.id = 4u, .text = L"Four"},
        TreeItemData{.id = 5u, .text = L"Five"},
    });

    tree.SetModel(&model);
    tree.SetSelectedItemId(3u);

    Require(tree.OnKeyDown(host, VK_END, 0), "tree end is handled");
    Require(tree.GetSelectedItemId().has_value(), "tree end keeps a selected item");
    Require(tree.GetSelectedItemId().value() == 5u, "tree end selects the last visible item");

    Require(tree.OnKeyDown(host, VK_HOME, 0), "tree home is handled");
    Require(tree.GetSelectedItemId().has_value(), "tree home keeps a selected item");
    Require(tree.GetSelectedItemId().value() == 1u, "tree home selects the first visible item");
}

void TestTreePageAndBoundaryKeysClampAtExtremes()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    Tree tree;
    tree.SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 116.0f));

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"One"},
        TreeItemData{.id = 2u, .text = L"Two"},
        TreeItemData{.id = 3u, .text = L"Three"},
        TreeItemData{.id = 4u, .text = L"Four"},
        TreeItemData{.id = 5u, .text = L"Five"},
        TreeItemData{.id = 6u, .text = L"Six"},
        TreeItemData{.id = 7u, .text = L"Seven"},
    });

    tree.SetModel(&model);
    tree.SetSelectedItemId(1u);

    Require(tree.OnKeyDown(host, VK_HOME, 0), "tree home is handled at the first visible item");
    Require(tree.GetSelectedItemId().has_value(), "tree home at the first visible item keeps a selected item");
    Require(tree.GetSelectedItemId().value() == 1u, "tree home clamps at the first visible item");

    Require(tree.OnKeyDown(host, VK_PRIOR, 0), "tree page up is handled at the first visible item");
    Require(tree.GetSelectedItemId().has_value(), "tree page up at the first visible item keeps a selected item");
    Require(tree.GetSelectedItemId().value() == 1u, "tree page up clamps at the first visible item");

    tree.SetSelectedItemId(7u);

    Require(tree.OnKeyDown(host, VK_END, 0), "tree end is handled at the last visible item");
    Require(tree.GetSelectedItemId().has_value(), "tree end at the last visible item keeps a selected item");
    Require(tree.GetSelectedItemId().value() == 7u, "tree end clamps at the last visible item");

    Require(tree.OnKeyDown(host, VK_NEXT, 0), "tree page down is handled at the last visible item");
    Require(tree.GetSelectedItemId().has_value(), "tree page down at the last visible item keeps a selected item");
    Require(tree.GetSelectedItemId().value() == 7u, "tree page down clamps at the last visible item");
}

void TestTreeMouseWheelScrollAffectsLaterHitTesting()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    Tree tree;
    tree.SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 116.0f));

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"One"},
        TreeItemData{.id = 2u, .text = L"Two"},
        TreeItemData{.id = 3u, .text = L"Three"},
        TreeItemData{.id = 4u, .text = L"Four"},
        TreeItemData{.id = 5u, .text = L"Five"},
        TreeItemData{.id = 6u, .text = L"Six"},
        TreeItemData{.id = 7u, .text = L"Seven"},
    });

    RecordingTreeDelegate delegate;
    tree.SetModel(&model);
    tree.SetDelegate(&delegate);

    Require(tree.OnMouseWheel(host, D2D1::Point2F(40.0f, 16.0f), -120.0f, 0), "tree wheel scroll is handled");
    SettleScrollMotionForTest(host, tree);
    Require(tree.OnMouseDown(host, D2D1::Point2F(40.0f, 16.0f), false, 0), "tree click after wheel scroll is handled");
    Require(tree.GetSelectedItemId().has_value(), "tree click after wheel scroll keeps a selected item");
    Require(tree.GetSelectedItemId().value() == 4u, "tree wheel scroll updates hit-testing for later pointer selection");
    Require(delegate.selectionChangedCount == 1u, "tree click after wheel scroll notifies selection");
    Require(delegate.lastSelectedItemId == 4u, "tree click after wheel scroll selects the scrolled top row");
}

void TestTreeScrollbarThumbGutterDragThroughWindowHost()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 120.0f));
    tree->SetRowHeightDip(24.0f);

    MutableTreeModel model;
    std::vector<TreeItemData> items;
    items.reserve(40u);
    for (uint64_t id = 1u; id <= 40u; ++id)
    {
        items.push_back(TreeItemData{.id = id, .text = L"Item " + std::to_wstring(id)});
    }
    model.SetVisibleItems(std::move(items));
    tree->SetModel(&model);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 120.0f));

    const ThemePalette theme             = MakeAnimatedTestThemePalette(true);
    const TreeScrollbarVisualState state = tree->DebugGetScrollbarVisualState(theme);
    Require(state.hasVerticalScrollbar, "tree exposes a vertical scrollbar for thumb gutter drag");
    RequireRectHasArea(state.verticalThumbRect, "tree exposes a visible vertical scrollbar thumb for gutter drag");

    const LONG gutterX = static_cast<LONG>(std::floor(state.verticalTrackRect.left + 1.0f));
    const LONG thumbY  = static_cast<LONG>(std::lround((state.verticalThumbRect.top + state.verticalThumbRect.bottom) * 0.5f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(gutterX, thumbY), handled));
    Require(handled, "tree handles scrollbar thumb gutter mouse-down as a drag");

    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(gutterX, thumbY + 48), handled));
    Require(handled, "tree handles captured scrollbar thumb gutter mouse-move");
    Require(tree->DebugGetVerticalScrollDip() > 0.5f, "tree thumb gutter drag moves the vertical scroll offset");

    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(gutterX, thumbY + 48), handled));
    Require(handled, "tree handles captured scrollbar thumb gutter mouse-up");
}

void TestTreeLargeWheelDeltaUsesFullMagnitude()
{
    using namespace DxUi;

    const auto populateTree = [](MutableTreeModel& model) noexcept
    {
        std::vector<TreeItemData> items;
        items.reserve(20u);
        for (uint64_t id = 1u; id <= 20u; ++id)
        {
            items.push_back(TreeItemData{.id = id, .text = L"Item " + std::to_wstring(id)});
        }
        model.SetVisibleItems(std::move(items));
    };

    WindowHost host;

    EnableMotionForTest(host);
    Tree singleStepTree;
    singleStepTree.SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 116.0f));
    MutableTreeModel singleStepModel;
    populateTree(singleStepModel);
    singleStepTree.SetModel(&singleStepModel);

    Require(singleStepTree.OnMouseWheel(host, D2D1::Point2F(40.0f, 16.0f), -static_cast<float>(WHEEL_DELTA), 0),
            "tree wheel magnitude test handles a single wheel delta");
    SettleScrollMotionForTest(host, singleStepTree);
    const size_t singleStepFirstVisibleIndex = singleStepTree.DebugGetFirstVisibleIndex();
    Require(singleStepFirstVisibleIndex > 0u, "single tree wheel delta advances the visible tree rows");

    Tree doubleStepTree;
    doubleStepTree.SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 116.0f));
    MutableTreeModel doubleStepModel;
    populateTree(doubleStepModel);
    doubleStepTree.SetModel(&doubleStepModel);

    Require(doubleStepTree.OnMouseWheel(host, D2D1::Point2F(40.0f, 16.0f), -static_cast<float>(WHEEL_DELTA * 2), 0),
            "tree wheel magnitude test handles a double wheel delta");
    SettleScrollMotionForTest(host, doubleStepTree);
    Require(doubleStepTree.DebugGetFirstVisibleIndex() == singleStepFirstVisibleIndex * 2u,
            "double tree wheel delta advances by twice the single-step row movement");
}

void TestTreeAccumulatesPartialWheelDelta()
{
    using namespace DxUi;

    const auto populateTree = [](MutableTreeModel& model) noexcept
    {
        std::vector<TreeItemData> items;
        items.reserve(20u);
        for (uint64_t id = 1u; id <= 20u; ++id)
        {
            items.push_back(TreeItemData{.id = id, .text = L"Item " + std::to_wstring(id)});
        }
        model.SetVisibleItems(std::move(items));
    };

    WindowHost host;

    EnableMotionForTest(host);
    Tree singleStepTree;
    singleStepTree.SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 116.0f));
    MutableTreeModel singleStepModel;
    populateTree(singleStepModel);
    singleStepTree.SetModel(&singleStepModel);

    Require(singleStepTree.OnMouseWheel(host, D2D1::Point2F(40.0f, 16.0f), -static_cast<float>(WHEEL_DELTA), 0),
            "tree partial wheel-delta test handles the full-delta baseline");
    SettleScrollMotionForTest(host, singleStepTree);
    const size_t singleStepFirstVisibleIndex = singleStepTree.DebugGetFirstVisibleIndex();
    const double notchDip                    = singleStepTree.DebugGetVerticalScrollOffsetDip();

    Tree partialStepTree;
    partialStepTree.SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 116.0f));
    MutableTreeModel partialStepModel;
    populateTree(partialStepModel);
    partialStepTree.SetModel(&partialStepModel);

    Require(partialStepTree.OnMouseWheel(host, D2D1::Point2F(40.0f, 16.0f), -static_cast<float>(WHEEL_DELTA / 2), 0),
            "tree partial wheel-delta test handles the first half wheel delta");
    // W5.7: a fraction of a notch (a precision touchpad) scrolls pixel-exact and at once, by its share of a notch's distance.
    Require(std::abs(partialStepTree.DebugGetVerticalScrollOffsetDip() - notchDip * 0.5) <= 1e-6,
            "half a tree wheel delta scrolls half a notch's distance at once");

    Require(partialStepTree.OnMouseWheel(host, D2D1::Point2F(40.0f, 16.0f), -static_cast<float>(WHEEL_DELTA / 2), 0),
            "tree partial wheel-delta test handles the second half wheel delta");
    SettleScrollMotionForTest(host, partialStepTree);
    Require(partialStepTree.DebugGetFirstVisibleIndex() == singleStepFirstVisibleIndex,
            "two half tree wheel deltas accumulate to the same row movement as one full step");
}

// A flat tree of a million items whose rows are computed, never stored.
class MillionItemTreeModel final : public DxUi::ITreeModel
{
public:
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return 1'000'000u;
    }
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& outItem) const override
    {
        outItem.id   = visibleIndex + 1u;
        outItem.text = L"Item";
    }
    [[nodiscard]] std::optional<size_t> FindVisibleItemById(uint64_t itemId) const noexcept override
    {
        if (itemId == 0u || itemId > 1'000'000u)
            return std::nullopt;
        return static_cast<size_t>(itemId - 1u);
    }
};

// W5.7: the tree's offset is a double, so a million rows (past float's 2^24 DIP) still place every row exactly.
void TestTreeKeepsExactRowsBeyondFloatPrecision()
{
    using namespace DxUi;
    Tree tree;
    tree.SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 116.0f));
    MillionItemTreeModel model;
    tree.SetModel(&model);
    const std::optional<D2D1_RECT_F> top0 = tree.GetVisibleItemHitRect(0u);
    const std::optional<D2D1_RECT_F> top1 = tree.GetVisibleItemHitRect(1u);
    Require(top0.has_value() && top1.has_value(), "the first two rows are on screen");
    const double rowHeight = static_cast<double>(top1->top) - static_cast<double>(top0->top);
    Require(rowHeight > 0.0 && rowHeight * 1'000'000.0 > 16'777'216.0, "a million rows run past 2^24 DIP");

    const double farOffset = (800'000.0 * rowHeight) + 7.0;
    Require(static_cast<double>(static_cast<float>(farOffset)) != farOffset, "the offset is one no float holds");
    tree.DebugSetVerticalScrollOffset(farOffset);
    Require(tree.DebugGetVerticalScrollOffsetDip() == farOffset, "a pixel offset past 2^24 DIP is kept exactly");
    // Row 800000 starts 7 DIP above the top (a hit rectangle may be clipped there); the next row shows where it is placed.
    const std::optional<D2D1_RECT_F> row = tree.GetVisibleItemHitRect(800'001u);
    Require(row.has_value() && static_cast<double>(row->top) == static_cast<double>(top1->top) - 7.0,
            "row 800001 is drawn 7 DIP above where row 1 is drawn at the top, not rounded to a float offset");
    Require(tree.FindVisibleItemAtPoint(D2D1::Point2F(40.0f, top0->top - 7.0f + static_cast<float>(rowHeight) + 1.0f)).value_or(0u) == 800'001u,
            "and the point just below it hits row 800001");
}

// W5.7: a touch contact pans the tree past 8 DIP and the content follows it exactly; the pan selects nothing and a tap
// selects the item it pressed.
void TestTreeTouchPanFollowsTheContactAndATapSelects()
{
    using namespace DxUi;
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 116.0f));
    MillionItemTreeModel model;
    tree->SetModel(&model);
    host.SetRoot(std::move(root));
    host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 116.0f));
    host.DebugSetAnimationClockForTest(1'000u);
    const auto restore = wil::scope_exit([&]
    {
        host.DebugSetAnimationClockForTest(std::nullopt);
        host.DebugSetPointerDevice(PointerDevice::Mouse);
    });
    const auto contact = [&](uint32_t id, uint64_t timeUs)
    {
        PointerDetails details;
        details.device = PointerDevice::Touch;
        details.id     = id;
        details.timeUs = timeUs;
        host.DebugSetPointerDetails(details);
    };

    contact(4u, 1'000'000u);
    static_cast<void>(tree->OnMouseDown(host, D2D1::Point2F(40.0f, 90.0f), false, 0u));
    contact(4u, 1'010'000u);
    static_cast<void>(tree->OnMouseMove(host, D2D1::Point2F(40.0f, 84.0f), 0u));
    Require(tree->DebugGetVerticalScrollOffsetDip() == 0.0, "within the slop the tree does not move");
    Require(! HeldPressAccess::PressIsHeldGesture(tree), "a still finger within the slop is no held gesture: it may still long-press");
    contact(4u, 1'020'000u);
    static_cast<void>(tree->OnMouseMove(host, D2D1::Point2F(40.0f, 80.0f), 0u));
    contact(4u, 1'030'000u);
    static_cast<void>(tree->OnMouseMove(host, D2D1::Point2F(40.0f, 50.0f), 0u));
    Require(tree->DebugGetVerticalScrollOffsetDip() == 30.0, "past the slop the content follows the contact exactly");
    Require(HeldPressAccess::PressIsHeldGesture(tree), "a started pan is a held gesture: its lift never long-presses");
    contact(4u, 1'040'000u);
    static_cast<void>(tree->OnMouseUp(host, D2D1::Point2F(40.0f, 50.0f), false, 0u));
    SettleScrollMotionForTest(host, *tree);
    Require(! tree->GetSelectedItemId().has_value(), "a pan selects nothing");
    Require(tree->DebugGetVerticalScrollOffsetDip() == 30.0, "under reduced motion the content rests where the contact left it");

    const std::optional<size_t> under = tree->FindVisibleItemAtPoint(D2D1::Point2F(40.0f, 60.0f));
    Require(under.has_value(), "a row is under the tap");
    contact(5u, 2'000'000u);
    static_cast<void>(tree->OnMouseDown(host, D2D1::Point2F(40.0f, 60.0f), false, 0u));
    contact(5u, 2'050'000u);
    static_cast<void>(tree->OnMouseUp(host, D2D1::Point2F(40.0f, 61.0f), false, 0u));
    Require(tree->GetSelectedItemId().value_or(0u) == *under + 1u, "a tap selects the item under its press");
}

namespace
{
// A host whose root is a panel holding a 220 x 116 tree of a million rows, for the W5.7 review tests.
struct TouchTreeScene
{
    DxUi::WindowHost host;
    MillionItemTreeModel model;
    DxUi::Tree* tree = nullptr;

    TouchTreeScene(const TouchTreeScene&)            = delete;
    TouchTreeScene& operator=(const TouchTreeScene&) = delete;
    TouchTreeScene(TouchTreeScene&&)                 = delete;
    TouchTreeScene& operator=(TouchTreeScene&&)      = delete;
    ~TouchTreeScene()
    {
        host.DebugSetAnimationClockForTest(std::nullopt);
        host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    }
    TouchTreeScene()
    {
        auto root = std::make_unique<DxUi::Panel>();
        tree      = root->AddChild<DxUi::Tree>();
        tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 116.0f));
        tree->SetModel(&model);
        host.SetRoot(std::move(root));
        host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 116.0f));
        host.DebugSetAnimationClockForTest(1'000u);
    }
    void Contact(uint32_t id, uint64_t timeUs)
    {
        DxUi::PointerDetails details;
        details.device = DxUi::PointerDevice::Touch;
        details.id     = id;
        details.timeUs = timeUs;
        host.DebugSetPointerDetails(details);
    }
};
} // namespace

// W5.7 review point 13: a contact that leaves the slop sideways is no tap: nothing is selected at its release.
void TestTreeSidewaysSwipeIsNoTap()
{
    TouchTreeScene scene;
    scene.Contact(4u, 1'000'000u);
    static_cast<void>(scene.tree->OnMouseDown(scene.host, D2D1::Point2F(40.0f, 60.0f), false, 0u));
    scene.host.CaptureMouse(scene.tree);
    scene.Contact(4u, 1'010'000u);
    static_cast<void>(scene.tree->OnMouseMove(scene.host, D2D1::Point2F(100.0f, 61.0f), 0u));
    scene.Contact(4u, 1'020'000u);
    static_cast<void>(scene.tree->OnMouseUp(scene.host, D2D1::Point2F(100.0f, 61.0f), false, 0u));
    scene.host.ReleaseMouseCapture();
    Require(! scene.tree->GetSelectedItemId().has_value(), "W5.7 review point 13: a sideways swipe on a tree selects nothing at its release");
    Require(scene.tree->DebugGetVerticalScrollOffsetDip() == 0.0, "and scrolls nothing");
}

// W5.7 review H2: a tree whose pan lost its capture without a capture-loss callback (another party called
// ControlHost::ReleaseMouseCapture while it panned) takes the next press.
void TestTreeDetachedMidPanTakesTheNextPress()
{
    TouchTreeScene scene;
    scene.Contact(4u, 1'000'000u);
    static_cast<void>(scene.tree->OnMouseDown(scene.host, D2D1::Point2F(40.0f, 90.0f), false, 0u));
    scene.host.CaptureMouse(scene.tree);
    scene.Contact(4u, 1'010'000u);
    static_cast<void>(scene.tree->OnMouseMove(scene.host, D2D1::Point2F(40.0f, 80.0f), 0u));
    scene.Contact(4u, 1'020'000u);
    static_cast<void>(scene.tree->OnMouseMove(scene.host, D2D1::Point2F(40.0f, 50.0f), 0u));
    Require(scene.tree->DebugGetVerticalScrollOffsetDip() == 30.0, "the pan scrolled 30 DIP");
    scene.host.ReleaseMouseCapture(); // another party ends the capture without telling the tree
    scene.host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    const std::optional<size_t> under = scene.tree->FindVisibleItemAtPoint(D2D1::Point2F(40.0f, 60.0f));
    Require(under.has_value(), "a row is under the mouse press");
    static_cast<void>(scene.tree->OnMouseDown(scene.host, D2D1::Point2F(40.0f, 60.0f), false, 0u));
    static_cast<void>(scene.tree->OnMouseUp(scene.host, D2D1::Point2F(40.0f, 60.0f), false, 0u));
    Require(scene.tree->GetSelectedItemId().value_or(0u) == *under + 1u,
            "W5.7 review H2: the stale pan is dropped and the mouse press selects the row under it");
}

// W5.7 review M3: a tap that stops a fling selects nothing.
void TestTreeTapThatStopsAFlingSelectsNothing()
{
    TouchTreeScene scene;
    EnableMotionForTest(scene.host);
    uint64_t tickMs = 1'000u;
    float y         = 110.0f;
    scene.Contact(3u, 5'000'000u);
    static_cast<void>(scene.tree->OnMouseDown(scene.host, D2D1::Point2F(40.0f, y), false, 0u));
    scene.host.CaptureMouse(scene.tree);
    for (uint64_t sample = 1u; sample <= 12u; ++sample)
    {
        y -= 8.0f;
        tickMs += 8u;
        scene.host.DebugSetAnimationClockForTest(tickMs);
        scene.Contact(3u, 5'000'000u + (sample * 8'000u));
        static_cast<void>(scene.tree->OnMouseMove(scene.host, D2D1::Point2F(40.0f, y), 0u));
    }
    static_cast<void>(scene.tree->OnMouseUp(scene.host, D2D1::Point2F(40.0f, y), false, 0u));
    scene.host.ReleaseMouseCapture();
    tickMs += 16u;
    scene.host.DebugSetAnimationClockForTest(tickMs);
    Require(scene.tree->Tick(scene.host, tickMs), "the release flings");
    scene.Contact(6u, 6'000'000u);
    static_cast<void>(scene.tree->OnMouseDown(scene.host, D2D1::Point2F(40.0f, 60.0f), false, 0u));
    scene.Contact(6u, 6'050'000u);
    static_cast<void>(scene.tree->OnMouseUp(scene.host, D2D1::Point2F(40.0f, 60.0f), false, 0u));
    Require(! scene.tree->GetSelectedItemId().has_value(), "W5.7 review M3: the tap that stopped the fling selects nothing");
    Require(! scene.tree->Tick(scene.host, tickMs + 100u), "and the tree rests where it was caught");
}

// W5.7 review M4: the drop a reorder drag shows follows the rows the wheel spring moves under a still pointer, at every
// step of the spring and not only at the notch.
void TestTreeReorderDropFollowsTheWheelSpring()
{
    using namespace DxUi;
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    MutableTreeModel model;
    std::vector<TreeItemData> items;
    for (uint64_t id = 1u; id <= 60u; ++id)
        items.push_back(TreeItemData{.id = id, .text = L"Item " + std::to_wstring(id)});
    model.SetVisibleItems(std::move(items));
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 236.0f));
    tree->SetReorderEnabled(true);
    tree->SetModel(&model);
    host.SetRoot(std::move(root));
    host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 236.0f));
    EnableMotionForTest(host);
    ApplyWheelScrollLinesForTest(host, 3u);
    host.DebugSetAnimationClockForTest(1'000u);
    const auto restore                     = wil::scope_exit([&]
    {
        ApplyWheelScrollLinesForTest(host, std::nullopt);
        host.DebugSetAnimationClockForTest(std::nullopt);
    });
    const std::optional<D2D1_RECT_F> first = tree->GetVisibleItemHitRect(1u);
    const std::optional<D2D1_RECT_F> third = tree->GetVisibleItemHitRect(3u);
    Require(first.has_value() && third.has_value(), "rows 1 and 3 are on screen");
    const D2D1_POINT_2F from  = D2D1::Point2F(40.0f, (first->top + first->bottom) * 0.5f);
    const D2D1_POINT_2F still = D2D1::Point2F(40.0f, third->top + 2.0f);
    Require(tree->OnMouseDown(host, from, false, 0u) && tree->OnMouseMove(host, still, 0u), "a mouse reorder drag reaches row 3");
    Require(tree->DebugGetReorderDrop().has_value() && tree->DebugGetReorderDrop()->targetId == 4u, "the drop is before row 3 (id 4)");
    Require(tree->OnMouseWheel(host, still, -static_cast<float>(WHEEL_DELTA), 0u), "a notch is handled during the drag");
    SettleScrollMotionForTest(host, *tree);
    const std::optional<size_t> under = tree->FindVisibleItemAtPoint(still);
    Require(under.has_value() && *under == 6u, "the spring moved three rows under the still pointer");
    Require(tree->DebugGetReorderDrop().has_value() && tree->DebugGetReorderDrop()->targetId == *under + 1u,
            std::format("W5.7 review M4: the drop follows the row the spring brought under the pointer (shows id {}, expected {})",
                        tree->DebugGetReorderDrop().has_value() ? tree->DebugGetReorderDrop()->targetId : 0u,
                        *under + 1u)
                .c_str());
    static_cast<void>(tree->OnKeyDown(host, VK_ESCAPE, 0u));
    static_cast<void>(tree->OnMouseUp(host, still, false, 0u));
}

// W5.7 review (a): a notch springs over frames the HOST schedules: in flight the first row is cut by the top edge (the offset
// is between two rows); at rest three rows have scrolled, the offset stands on a row boundary and the host asks for nothing.
void TestTreeWheelSpringRunsOnTheHostsFrames()
{
    using namespace DxUi;
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    MutableTreeModel model;
    std::vector<TreeItemData> items;
    for (uint64_t id = 1u; id <= 60u; ++id)
        items.push_back(TreeItemData{.id = id, .text = L"Item " + std::to_wstring(id)});
    model.SetVisibleItems(std::move(items));
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 236.0f));
    tree->SetModel(&model);
    host.SetRoot(std::move(root));
    host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 236.0f));
    EnableMotionForTest(host);
    ApplyWheelScrollLinesForTest(host, 3u);
    uint64_t tickMs = 1'000u;
    host.DebugSetAnimationClockForTest(tickMs);
    const auto restore                      = wil::scope_exit([&]
    {
        ApplyWheelScrollLinesForTest(host, std::nullopt);
        host.DebugSetAnimationClockForTest(std::nullopt);
    });
    const std::optional<D2D1_RECT_F> first  = tree->GetVisibleItemHitRect(0u);
    const std::optional<D2D1_RECT_F> second = tree->GetVisibleItemHitRect(1u);
    Require(first.has_value() && second.has_value(), "rows 0 and 1 are on screen");
    const double rowDip = static_cast<double>(second->top - first->top);
    Require(tree->OnMouseWheel(host, D2D1::Point2F(40.0f, 16.0f), -static_cast<float>(WHEEL_DELTA), 0u), "a notch is handled");
    Require(tree->DebugGetVerticalScrollOffsetDip() < 3.0 * rowDip, "the notch does not land at once");
    bool sawInFlight = false;
    bool asking      = true;
    int frames       = 0;
    for (; frames < 200 && asking; ++frames)
    {
        tickMs += 16u;
        host.DebugSetAnimationClockForTest(tickMs);
        asking              = host.DebugAnimationTickForTest(tickMs);
        const double offset = tree->DebugGetVerticalScrollOffsetDip();
        sawInFlight         = sawInFlight || (asking && offset > 0.0 && offset < 3.0 * rowDip && std::fmod(offset, rowDip) != 0.0);
    }
    Require(sawInFlight && frames > 2, std::format("the host's frames show the spring between two rows ({} frames)", frames).c_str());
    Require(! asking && tree->GetFirstVisibleItemIndex() == 3u && tree->DebugGetVerticalScrollOffsetDip() == 3.0 * rowDip,
            std::format("the spring lands on three rows (first {}, offset {:.3f})", tree->GetFirstVisibleItemIndex(), tree->DebugGetVerticalScrollOffsetDip())
                .c_str());
}

// A notch scrolls the lines the user chose in the mouse settings, read again when a window host receives WM_SETTINGCHANGE;
// "one screen at a time" (WHEEL_PAGESCROLL) scrolls the page Page Down moves.
void TestTreeWheelScrollsTheUsersLinesPerNotch()
{
    using namespace DxUi;

    const auto populate = [](Tree& tree, MutableTreeModel& model)
    {
        std::vector<TreeItemData> items;
        items.reserve(60u);
        for (uint64_t id = 1u; id <= 60u; ++id)
            items.push_back(TreeItemData{.id = id, .text = L"Item " + std::to_wstring(id)});
        model.SetVisibleItems(std::move(items));
        tree.SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 236.0f));
        tree.SetModel(&model);
    };
    const auto notch = [](WindowHost& host, Tree& tree)
    {
        const bool handled = tree.OnMouseWheel(host, D2D1::Point2F(40.0f, 16.0f), -static_cast<float>(WHEEL_DELTA), 0u);
        SettleScrollMotionForTest(host, tree);
        return handled;
    };

    WindowHost host;
    ApplyWheelScrollLinesForTest(host, 5u);
    Tree lines;
    MutableTreeModel linesModel;
    populate(lines, linesModel);
    Require(notch(host, lines), "a notch is handled");
    Require(lines.GetFirstVisibleItemIndex() == 5u, "with the setting at 5 one notch moves 5 rows");

    Tree keyed;
    MutableTreeModel keyedModel;
    populate(keyed, keyedModel);
    Require(keyed.OnKeyDown(host, VK_NEXT, 0u) && keyed.GetFocusedItemId().has_value(), "Page Down moves the focus a page");
    const size_t pageRows = static_cast<size_t>(keyed.GetFocusedItemId().value() - 1u);
    Require(pageRows > 5u, "the tree's page is longer than five rows");

    ApplyWheelScrollLinesForTest(host, WHEEL_PAGESCROLL);
    Tree paged;
    MutableTreeModel pagedModel;
    populate(paged, pagedModel);
    Require(notch(host, paged) && paged.GetFirstVisibleItemIndex() == pageRows, "with one screen at a time a notch moves the page Page Down moves");

    ApplyWheelScrollLinesForTest(host, std::nullopt);
}

// Rows sit at whole-row positions offset by the scroll, so after a scrollbar drag the first and last visible rows straddle
// the viewport's edges. Nothing such a row paints, nor the reorder marker on it, may reach past the tree's frame: outside
// the frame the window looks as it does with an empty tree, while inside the viewport the rows' visible parts still paint.
void TestTreeRowsStraddlingTheViewportEdgesPaintOnlyInsideIt()
{
    using namespace DxUi;

    AttachedHostWindow window;
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(16.0f, 40.0f, 240.0f, 136.0f));
    tree->SetReorderEnabled(true);
    MutableTreeModel model;
    std::vector<TreeItemData> items;
    for (uint64_t id = 1u; id <= 20u; ++id)
    {
        // Every row is a parent, so the middle of the row that straddles the bottom edge is an inside drop.
        items.push_back(TreeItemData{.id = id, .text = L"Item " + std::to_wstring(id), .hasChildren = true});
    }
    model.SetVisibleItems(std::move(items));
    tree->SetModel(&model);
    // Selected before the scroll: selecting later would scroll the row wholly into view.
    tree->SetSelectedItemId(2u);
    window.Host().SetRoot(std::move(root));
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages();
    ControlHost& host = window.Host();

    // The row height follows the host's fonts, and the viewport is inset from the frame by the same amount on every side,
    // which the first row's top gives before any scroll. A viewport of 2.9 rows scrolled by 1.5 rows shows half of the
    // second row at its top and four tenths of the fifth at its bottom, and the window has room above and below the frame.
    const std::optional<D2D1_RECT_F> firstRow = tree->GetVisibleItemHitRect(0u);
    Require(firstRow.has_value() && firstRow->bottom > firstRow->top, "the first row has a rectangle");
    const float rowHeight = firstRow->bottom - firstRow->top;
    const float inset     = firstRow->top - tree->GetBounds().top;
    tree->SetBounds(D2D1::RectF(16.0f, 40.0f, 240.0f, 40.0f + (2.0f * inset) + (2.9f * rowHeight)));
    const D2D1_RECT_F frame    = tree->GetBounds();
    const float viewportTop    = frame.top + inset;
    const float viewportBottom = frame.bottom - inset;

    // Only a thumb drag leaves a fraction of a row: the wheel and the keys scroll by whole rows.
    const TreeScrollbarVisualState scrollbar = tree->DebugGetScrollbarVisualState(host.GetTheme());
    Require(scrollbar.hasVerticalScrollbar, "the tree scrolls");
    const D2D1_RECT_F track = scrollbar.verticalTrackRect;
    const D2D1_RECT_F thumb = scrollbar.verticalThumbRect;
    const float available   = (track.bottom - track.top) - (thumb.bottom - thumb.top);
    const float extent      = (20.0f * rowHeight) - (viewportBottom - viewportTop);
    Require(available > 0.0f && extent > 0.0f, "the thumb has room to move");
    const D2D1_POINT_2F grab   = D2D1::Point2F((thumb.left + thumb.right) * 0.5f, (thumb.top + thumb.bottom) * 0.5f);
    const D2D1_POINT_2F dragTo = D2D1::Point2F(grab.x, grab.y + (1.5f * rowHeight * available / extent));
    Require(tree->OnMouseDown(host, grab, false, 0u) && tree->OnMouseMove(host, dragTo, 0u), "the thumb drag scrolls");
    static_cast<void>(tree->OnMouseUp(host, dragTo, false, 0u));

    std::optional<size_t> topRow;
    std::optional<size_t> bottomRow;
    for (size_t index = 0u; index < 20u; ++index)
    {
        if (const std::optional<D2D1_RECT_F> rect = tree->GetVisibleItemHitRect(index))
        {
            if (rect->top < viewportTop && rect->bottom > viewportTop)
            {
                topRow = index;
            }
            if (rect->top < viewportBottom && rect->bottom > viewportBottom)
            {
                bottomRow = index;
            }
        }
    }
    Require(topRow == 1u && bottomRow.has_value(), "the selected row straddles the top edge and another row the bottom edge");
    const D2D1_RECT_F top    = tree->GetVisibleItemHitRect(topRow.value()).value();
    const D2D1_RECT_F bottom = tree->GetVisibleItemHitRect(bottomRow.value()).value();
    const float bottomShown  = (viewportBottom - bottom.top) / rowHeight;
    Require(viewportTop - top.top > 0.2f * rowHeight && top.bottom - viewportTop > 0.2f * rowHeight && bottomShown > 0.3f && bottomShown < 0.8f,
            "each row straddles its edge by a good part of a row");
    // In the visible part of the bottom row and in its middle half, where a drop goes inside it.
    const D2D1_POINT_2F inBottomRow = D2D1::Point2F((bottom.left + bottom.right) * 0.5f, bottom.top + (0.5f * (0.25f + bottomShown) * rowHeight));
    Require(tree->OnMouseMove(host, inBottomRow, 0u), "the pointer hovers the row that straddles the bottom edge");
    WindowHostBitmapCapture straddling;
    Require(host.DebugCaptureBitmap(straddling), "capture the rows that straddle both edges");

    // A row drag over the bottom row shows the reorder marker on it. The pressed row is wholly visible, so the press
    // scrolls nothing.
    const float scrollDip                    = tree->DebugGetVerticalScrollDip();
    const std::optional<D2D1_RECT_F> pressed = tree->GetVisibleItemHitRect(topRow.value() + 1u);
    Require(pressed.has_value() && pressed->top >= viewportTop && pressed->bottom <= viewportBottom, "a wholly visible row to drag");
    const D2D1_POINT_2F press = D2D1::Point2F((pressed->left + pressed->right) * 0.5f, (pressed->top + pressed->bottom) * 0.5f);
    Require(tree->OnMouseDown(host, press, false, 0u) && tree->OnMouseMove(host, inBottomRow, 0u), "the row drag reaches the bottom row");
    Require(tree->DebugGetVerticalScrollDip() == scrollDip, "the row drag scrolled nothing");
    WindowHostBitmapCapture marker;
    Require(host.DebugCaptureBitmap(marker), "capture the reorder marker on the bottom row");
    Require(tree->OnKeyDown(host, VK_ESCAPE, 0u), "escape cancels the row drag");
    static_cast<void>(tree->OnMouseUp(host, inBottomRow, false, 0u));

    // The same window with an empty tree: the frame alone.
    MutableTreeModel empty;
    tree->SetModel(&empty);
    WindowHostBitmapCapture frameOnly;
    Require(host.DebugCaptureBitmap(frameOnly), "capture the empty tree");
    Require(straddling.widthPx == frameOnly.widthPx && straddling.heightPx == frameOnly.heightPx && marker.widthPx == frameOnly.widthPx &&
                marker.heightPx == frameOnly.heightPx,
            "the captures have one size");

    // Pixel rows kept two pixels clear of the frame's antialiased border and of the clip's edge.
    const float scale          = host.GetDpi() / 96.0f;
    const auto pixelRow        = [scale](float dip) noexcept { return static_cast<UINT>((std::max)(0.0f, std::floor(dip * scale))); };
    const UINT aboveFrameEnd   = pixelRow(frame.top) - 2u;
    const UINT belowFrameBegin = (std::min)(frameOnly.heightPx, pixelRow(frame.bottom) + 3u);
    const auto differingInRows = [](const WindowHostBitmapCapture& actual, const WindowHostBitmapCapture& expected, UINT begin, UINT end) noexcept
    {
        size_t differing = 0u;
        for (UINT y = begin; y < end && y < actual.heightPx; ++y)
        {
            for (UINT x = 0u; x < actual.widthPx; ++x)
            {
                const size_t base = ((static_cast<size_t>(y) * actual.widthPx) + x) * 4u;
                for (size_t channel = 0u; channel < 4u; ++channel)
                {
                    const int delta = static_cast<int>(actual.bgraPixels[base + channel]) - static_cast<int>(expected.bgraPixels[base + channel]);
                    if (delta > 8 || delta < -8)
                    {
                        ++differing;
                        break;
                    }
                }
            }
        }
        return differing;
    };

    Require(differingInRows(straddling, frameOnly, 0u, aboveFrameEnd) == 0u, "nothing of the selected row that straddles the top edge paints above the frame");
    Require(differingInRows(straddling, frameOnly, belowFrameBegin, frameOnly.heightPx) == 0u,
            "nothing of the hovered row that straddles the bottom edge paints below the frame");
    Require(differingInRows(marker, frameOnly, belowFrameBegin, frameOnly.heightPx) == 0u,
            "nothing of the reorder marker on the row that straddles the bottom edge paints below the frame");
    Require(differingInRows(straddling, frameOnly, pixelRow(viewportTop) + 2u, pixelRow(top.bottom) - 1u) > 0u, "the visible part of the selected row paints");
    Require(differingInRows(straddling, frameOnly, pixelRow(bottom.top) + 2u, pixelRow(viewportBottom) - 1u) > 0u,
            "the visible part of the hovered row paints");
    Require(differingInRows(marker, frameOnly, pixelRow(bottom.top) + 2u, pixelRow(viewportBottom) - 1u) > 0u,
            "the reorder marker paints on the visible part of its row");
}
// A double-click without a meaning of its own is a second press: its second click on the scrollbar track pages again, as
// on a native scrollbar, and a second right-click opens the row's menu again. Both used to be dropped.
void TestTreeDoubleClicksWithoutARowMeaningActAsPresses()
{
    using namespace DxUi;

    WindowHost host;
    const ThemePalette theme = MakeDefaultThemePalette(false);
    host.SetTheme(theme);
    Tree tree;
    tree.SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 116.0f));
    MutableTreeModel model;
    std::vector<TreeItemData> items;
    for (uint64_t id = 1u; id <= 24u; ++id)
        items.push_back(TreeItemData{.id = id, .text = L"Item"});
    model.SetVisibleItems(std::move(items));
    RecordingTreeDelegate delegate;
    tree.SetModel(&model);
    tree.SetDelegate(&delegate);

    const TreeScrollbarVisualState state = tree.DebugGetScrollbarVisualState(theme);
    Require(state.hasVerticalScrollbar, "the tree shows a vertical scrollbar");
    const D2D1_POINT_2F track = D2D1::Point2F((state.verticalTrackRect.left + state.verticalTrackRect.right) * 0.5f, state.verticalTrackRect.bottom - 4.0f);
    Require(tree.OnMouseDown(host, track, false, 0), "a click on the track below the thumb is handled");
    static_cast<void>(tree.OnMouseUp(host, track, false, 0));
    const float afterFirst = tree.DebugGetVerticalScrollDip();
    Require(afterFirst > 0.0f, "a click on the track below the thumb pages down");
    Require(tree.OnMouseDoubleClick(host, track, false, 0), "the double-click's second click on the track is handled");
    static_cast<void>(tree.OnMouseUp(host, track, false, 0));
    Require(tree.DebugGetVerticalScrollDip() > afterFirst, "the double-click's second click pages again");

    const D2D1_POINT_2F row = D2D1::Point2F(40.0f, 10.0f);
    Require(tree.OnMouseDown(host, row, true, 0), "a right-click on a row is handled");
    static_cast<void>(tree.OnMouseUp(host, row, true, 0));
    Require(tree.OnMouseDoubleClick(host, row, true, 0), "a second right-click on the row is handled");
    static_cast<void>(tree.OnMouseUp(host, row, true, 0));
    Require(delegate.contextMenuCount == 2u, "a second right-click opens the row's menu again");
}

void TestTreeScrollbarFeedbackFollowsHoverAndDragState()
{
    using namespace DxUi;

    const auto thumbCenter = [](const D2D1_RECT_F& thumbRect) noexcept
    { return D2D1::Point2F((thumbRect.left + thumbRect.right) * 0.5f, (thumbRect.top + thumbRect.bottom) * 0.5f); };
    const auto trackPointOutsideThumb = [](const D2D1_RECT_F& trackRect, const D2D1_RECT_F& thumbRect) noexcept
    {
        const float x = (trackRect.left + trackRect.right) * 0.5f;
        const float y = (thumbRect.top - trackRect.top > 2.0f) ? ((trackRect.top + thumbRect.top) * 0.5f) : ((thumbRect.bottom + trackRect.bottom) * 0.5f);
        return D2D1::Point2F(x, y);
    };

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"One"},
        TreeItemData{.id = 2u, .text = L"Two"},
        TreeItemData{.id = 3u, .text = L"Three"},
        TreeItemData{.id = 4u, .text = L"Four"},
        TreeItemData{.id = 5u, .text = L"Five"},
        TreeItemData{.id = 6u, .text = L"Six"},
        TreeItemData{.id = 7u, .text = L"Seven"},
    });

    WindowHost host;

    EnableMotionForTest(host);
    const ThemePalette theme = MakeAnimatedTestThemePalette(true);
    host.SetTheme(theme);
    // W5.4: the hot colour moves in the Tree's motion block under spring.micro on its host's animation clock, held here so that
    // starts, ticks and readings line up exactly; a Tree with no host, or not yet painted, lands a hover change at once.
    auto ownedTree = std::make_unique<Tree>();
    Tree& tree     = *ownedTree;
    tree.SetModel(&model);
    host.SetRoot(std::move(ownedTree));
    tree.SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 116.0f));
    MarkPaintedForTest(tree);
    // The clock is set before a change (its start instant) and before each tick and reading. spring.micro (150 ms response,
    // critically damped) lands about 220 ms after its start; the 140 ms linear transition before it settled at 140 ms.
    const auto at     = [&](uint64_t tickMs) { host.DebugSetAnimationClockForTest(tickMs); };
    const auto tickAt = [&](uint64_t tickMs)
    {
        at(tickMs);
        return tree.Tick(host, tickMs);
    };
    uint64_t start = 1'000'000u;
    at(start);

    TreeScrollbarVisualState state = tree.DebugGetScrollbarVisualState(theme);
    Require(state.hasVerticalScrollbar, "tree scrollbar feedback test exposes a vertical scrollbar");
    Require(state.verticalTrackArgb == PackColorForTest(theme.scrollbarTrack), "tree scrollbar feedback starts with the idle track color");
    Require(state.verticalThumbArgb == PackColorForTest(theme.scrollbarThumb), "tree scrollbar feedback starts with the idle thumb color");
    RequireFloatNear(state.verticalTrackHotProgress, 0.0f, 0.0001f, "tree scrollbar feedback starts with no track hover progress");
    RequireFloatNear(state.verticalThumbHotProgress, 0.0f, 0.0001f, "tree scrollbar feedback starts with no thumb hover progress");

    const D2D1_POINT_2F verticalTrackPoint = trackPointOutsideThumb(state.verticalTrackRect, state.verticalThumbRect);
    Require(tree.OnMouseMove(host, verticalTrackPoint, 0), "tree scrollbar feedback handles track hover");
    state = tree.DebugGetScrollbarVisualState(theme);
    Require(state.verticalTrackHovered, "tree scrollbar feedback marks the track hovered");
    Require(! state.verticalThumbHovered, "tree scrollbar feedback keeps the thumb distinct from track hover");
    RequireFloatNear(state.verticalTrackHotProgress, 0.0f, 0.0001f, "tree scrollbar hover begins from the current track progress");
    RequireFloatNear(state.verticalThumbHotProgress, 0.0f, 0.0001f, "tree scrollbar hover begins from the current thumb progress");
    Require(tickAt(start), "tree scrollbar hover animation asks for frames from its start");
    Require(tickAt(start + 35u), "tree scrollbar hover animation continues mid-transition");
    state = tree.DebugGetScrollbarVisualState(theme);
    Require(state.verticalTrackHotProgress > 0.0f && state.verticalTrackHotProgress < 1.0f, "tree scrollbar hover exposes an in-flight track progress value");
    Require(state.verticalThumbHotProgress > 0.0f && state.verticalThumbHotProgress < 0.45f, "tree scrollbar hover exposes an in-flight thumb warmup value");
    Require(state.verticalTrackArgb != PackColorForTest(theme.scrollbarTrack), "tree scrollbar hover tints the track mid-transition");
    Require(state.verticalThumbArgb != PackColorForTest(theme.scrollbarThumb), "tree scrollbar hover warms the thumb mid-transition");
    uint64_t invalidations = host.DebugGetInvalidateCount();
    Require(! tickAt(start + 300u), "tree scrollbar hover lands and asks for no further frame");
    Require(host.DebugGetInvalidateCount() > invalidations, "tree scrollbar hover repaints its landing frame");
    state = tree.DebugGetScrollbarVisualState(theme);
    RequireFloatNear(state.verticalTrackHotProgress, 1.0f, 0.0001f, "tree scrollbar hover settles to a fully warm track");
    RequireFloatNear(state.verticalThumbHotProgress, 0.45f, 0.0001f, "tree scrollbar hover settles to the shared thumb warmup strength");

    start += 1'000u;
    at(start);
    const D2D1_POINT_2F verticalThumbPoint = thumbCenter(state.verticalThumbRect);
    Require(tree.OnMouseMove(host, verticalThumbPoint, 0), "tree scrollbar feedback handles thumb hover");
    state = tree.DebugGetScrollbarVisualState(theme);
    Require(state.verticalThumbHovered, "tree scrollbar feedback marks the thumb hovered");
    Require(! state.verticalTrackHovered, "tree scrollbar feedback clears track hover when the thumb is hovered");
    RequireFloatNear(state.verticalThumbHotProgress, 0.45f, 0.0001f, "tree scrollbar thumb hover continues from the track-hover warmup level");
    Require(tickAt(start), "tree scrollbar thumb-hover animation asks for frames from its start");
    Require(tickAt(start + 70u), "tree scrollbar thumb-hover animation continues mid-transition");
    state = tree.DebugGetScrollbarVisualState(theme);
    Require(state.verticalThumbHotProgress > 0.45f && state.verticalThumbHotProgress < 1.0f,
            "tree scrollbar thumb hover exposes an in-flight hot progress value");
    Require(! tickAt(start + 300u), "tree scrollbar thumb-hover animation lands and asks for no further frame");
    state = tree.DebugGetScrollbarVisualState(theme);
    RequireFloatNear(state.verticalThumbHotProgress, 1.0f, 0.0001f, "tree scrollbar thumb hover settles at the hot thumb strength");
    Require(state.verticalThumbArgb == PackColorForTest(theme.scrollbarThumbHot), "tree scrollbar feedback uses the hot thumb color after settling");

    Require(tree.OnMouseDown(host, verticalThumbPoint, false, 0), "tree scrollbar feedback handles thumb drag start");
    state = tree.DebugGetScrollbarVisualState(theme);
    Require(state.verticalThumbDragging, "tree scrollbar feedback marks the thumb as dragging");
    RequireFloatNear(state.verticalThumbHotProgress, 1.0f, 0.0001f, "tree scrollbar feedback keeps the thumb fully hot while dragging");
    Require(state.verticalThumbArgb == PackColorForTest(theme.scrollbarThumbHot), "tree scrollbar feedback keeps the thumb hot while dragging");

    const D2D1_POINT_2F dragPoint = D2D1::Point2F(verticalThumbPoint.x, std::min(state.verticalTrackRect.bottom - 6.0f, verticalThumbPoint.y + 24.0f));
    Require(tree.OnMouseMove(host, dragPoint, 0), "tree scrollbar feedback handles drag movement");
    state = tree.DebugGetScrollbarVisualState(theme);
    Require(state.verticalThumbDragging, "tree scrollbar feedback preserves drag state while the thumb moves");

    const D2D1_POINT_2F dragThumbPoint = thumbCenter(state.verticalThumbRect);
    Require(tree.OnMouseUp(host, dragThumbPoint, false, 0), "tree scrollbar feedback handles thumb drag release");
    state = tree.DebugGetScrollbarVisualState(theme);
    Require(! state.verticalThumbDragging, "tree scrollbar feedback clears drag state on release");
    Require(state.verticalThumbHovered, "tree scrollbar feedback keeps the thumb hot when the pointer releases over the thumb");

    start += 1'000u;
    at(start);
    Require(tree.OnMouseLeave(host), "tree scrollbar feedback handles mouse leave");
    state = tree.DebugGetScrollbarVisualState(theme);
    Require(! state.verticalTrackHovered && ! state.verticalThumbHovered, "tree scrollbar feedback clears hover state on leave");
    RequireFloatNear(state.verticalTrackHotProgress, 1.0f, 0.0001f, "tree scrollbar leave starts from the previously hot track state");
    RequireFloatNear(state.verticalThumbHotProgress, 1.0f, 0.0001f, "tree scrollbar leave starts from the previously hot thumb state");
    Require(tickAt(start), "tree scrollbar leave animation asks for frames from its start");
    Require(tickAt(start + 35u), "tree scrollbar leave animation continues mid-transition");
    state = tree.DebugGetScrollbarVisualState(theme);
    Require(state.verticalTrackHotProgress > 0.0f && state.verticalTrackHotProgress < 1.0f, "tree scrollbar leave exposes an in-flight track fade-out value");
    Require(state.verticalThumbHotProgress > 0.0f && state.verticalThumbHotProgress < 1.0f, "tree scrollbar leave exposes an in-flight thumb fade-out value");
    Require(! tickAt(start + 300u), "tree scrollbar leave animation lands and asks for no further frame");
    state = tree.DebugGetScrollbarVisualState(theme);
    RequireFloatNear(state.verticalTrackHotProgress, 0.0f, 0.0001f, "tree scrollbar leave settles back to the idle track state");
    RequireFloatNear(state.verticalThumbHotProgress, 0.0f, 0.0001f, "tree scrollbar leave settles back to the idle thumb state");
    Require(state.verticalTrackArgb == PackColorForTest(theme.scrollbarTrack), "tree scrollbar feedback restores the idle track color on leave");
    Require(state.verticalThumbArgb == PackColorForTest(theme.scrollbarThumb), "tree scrollbar feedback restores the idle thumb color on leave");
    invalidations = host.DebugGetInvalidateCount();
    Require(! tickAt(start + 400u) && host.DebugGetInvalidateCount() == invalidations, "settled tree scrollbar animation stops requesting ticks and repaints");
}

void TestTreeFocusVisualsRespectKeyboardFocusVisibilityAndHighContrast()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    const ThemePalette theme = MakeAnimatedTestThemePalette(true);
    Tree tree;

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"General"},
        TreeItemData{.id = 2u, .text = L"Viewers"},
    });

    tree.SetModel(&model);
    tree.SetSelectedItemId(2u);
    host.SetFocusControl(&tree);

    TreeDebugRowVisualState state{};
    Require(tree.DebugGetRowVisualState(theme, 1u, false, state), "tree focus visual test resolves the selected row state");
    Require(state.selected, "tree focus visual test keeps the selected row selected");
    Require(! state.showFocus, "tree pointer-focused row stays quiet when keyboard focus visibility is off");
    Require(state.iconArgb == state.textArgb, "tree selected row keeps icon chrome aligned with selected text chrome");
    Require(state.expanderArgb == state.textArgb, "tree selected row keeps expander chrome aligned with selected text chrome");
    Require(state.badgeFillArgb != 0u, "tree selected row exposes resolved badge fill chrome");
    Require(state.badgeTextArgb != 0u, "tree selected row exposes resolved badge text chrome");
    Require(state.focusArgb == 0u, "tree pointer-focused row does not expose focus-ring chrome when focus is hidden");

    Require(tree.DebugGetRowVisualState(theme, 1u, true, state), "tree focus visual test resolves the keyboard-focused row state");
    Require(state.showFocus, "tree keyboard-focused row shows focus chrome");
    Require(state.iconArgb == state.textArgb, "tree keyboard-focused selected row keeps icon chrome aligned with selected text chrome");
    Require(state.expanderArgb == state.textArgb, "tree keyboard-focused selected row keeps expander chrome aligned with selected text chrome");
    Require(state.focusArgb == PackColorForTest(ChooseContrastingTextColor(CompositeOverBackground(ColorFromArgb(state.fillArgb), theme.surfaceBackground))),
            "a selected Tree focus ring contrasts against the selection fill that it surrounds");

    ThemePalette highContrastTheme = theme;
    highContrastTheme.highContrast = true;
    Require(tree.DebugGetRowVisualState(highContrastTheme, 1u, false, state), "tree focus visual test resolves the high-contrast row state");
    Require(state.showFocus, "tree high-contrast focused row keeps a visible focus fallback even without keyboard focus visibility");
    Require(state.focusArgb == PackColorForTest(highContrastTheme.selectionText),
            "a selected high-contrast Tree focus ring preserves the explicit HighlightText pair");

    ThemeColors viewerTheme{.sizeBytes = sizeof(ThemeColors)};
    viewerTheme.backgroundArgb             = 0xFF11161Cu;
    viewerTheme.textArgb                   = 0xFFE7EDF8u;
    viewerTheme.selectionBackgroundArgb    = 0xFF4B7ECEu;
    viewerTheme.selectionTextArgb          = 0xFFF7FBFFu;
    viewerTheme.accentArgb                 = 0xFFD06657u;
    viewerTheme.alertErrorBackgroundArgb   = 0xFF5C1F25u;
    viewerTheme.alertErrorTextArgb         = 0xFFFFD8DCu;
    viewerTheme.alertWarningBackgroundArgb = 0xFF5A430Eu;
    viewerTheme.alertWarningTextArgb       = 0xFFFFE3A1u;
    viewerTheme.alertInfoBackgroundArgb    = 0xFF18324Au;
    viewerTheme.alertInfoTextArgb          = 0xFFD6E8FFu;
    viewerTheme.darkMode                   = TRUE;
    viewerTheme.highContrast               = FALSE;
    viewerTheme.rainbowMode                = FALSE;
    viewerTheme.darkBase                   = TRUE;

    const ThemePalette viewerPalette = MakeThemePalette(viewerTheme);
    Require(tree.DebugGetRowVisualState(viewerPalette, 0u, false, state), "tree focus visual test resolves the viewer-derived unselected row state");
    Require(! state.selected, "tree viewer-derived unselected row stays unselected");
    Require(state.iconArgb == PackColorForTest(ResolveListIconColor(viewerPalette, viewerPalette.text, false)),
            "tree viewer-derived unselected row uses the shared list-icon chrome");
    Require(state.expanderArgb == state.textArgb, "tree viewer-derived unselected row keeps expander chrome aligned with row text");
    Require(tree.DebugGetRowVisualState(viewerPalette, 1u, true, state), "tree focus visual test resolves the viewer-derived row state");
    Require(state.showFocus, "tree viewer-derived keyboard-focused row shows focus chrome");
    Require(state.iconArgb == state.textArgb, "tree viewer-derived selected row keeps icon chrome aligned with selected text chrome");
    Require(state.expanderArgb == state.textArgb, "tree viewer-derived selected row keeps expander chrome aligned with selected text chrome");
    Require(state.badgeFillArgb != 0u, "tree viewer-derived selected row exposes resolved badge fill chrome");
    Require(state.badgeTextArgb != 0u, "tree viewer-derived selected row exposes resolved badge text chrome");
    Require(state.badgeFillArgb != PackColorForTest(viewerPalette.accent), "tree viewer-derived selected row badge fill does not fall back to raw accent");
    Require(state.focusArgb ==
                PackColorForTest(ChooseContrastingTextColor(CompositeOverBackground(ColorFromArgb(state.fillArgb), viewerPalette.surfaceBackground))),
            "viewer-derived selected Tree focus ring contrasts against its painted selection fill");

    ThemePalette rainbowViewerPalette = viewerPalette;
    rainbowViewerPalette.rainbowMode  = true;
    Require(tree.DebugGetRowVisualState(rainbowViewerPalette, 1u, true, state), "Tree resolves a selected rainbow row with current focus");
    Require(state.usesRainbow, "selected focused Tree row uses its viewer text as a rainbow tint seed");
    Require(state.focusArgb ==
                PackColorForTest(ChooseContrastingTextColor(CompositeOverBackground(ColorFromArgb(state.fillArgb), rainbowViewerPalette.surfaceBackground))),
            "rainbow Tree focus ring contrasts against the actual resolved rainbow fill");

    const auto checkHighContrastFocusPair = [&](uint32_t backgroundArgb, uint32_t textArgb, uint32_t selectionArgb, uint32_t selectionTextArgb, bool darkBase)
    {
        ThemeColors colors{.sizeBytes = sizeof(ThemeColors)};
        colors.backgroundArgb          = backgroundArgb;
        colors.textArgb                = textArgb;
        colors.selectionBackgroundArgb = selectionArgb;
        colors.selectionTextArgb       = selectionTextArgb;
        colors.accentArgb              = 0xFF0078D4u;
        colors.darkMode                = darkBase ? TRUE : FALSE;
        colors.darkBase                = darkBase ? TRUE : FALSE;
        colors.highContrast            = TRUE;
        const ThemePalette palette     = MakeThemePalette(colors);
        Require(tree.DebugGetRowVisualState(palette, 1u, true, state), "Tree resolves a selected row for a supplied high-contrast palette");
        Require(state.focusArgb == PackColorForTest(palette.selectionText), "selected Tree focus ring uses the supplied High Contrast HighlightText token");
    };
    checkHighContrastFocusPair(0xFF202020u, 0xFFFFFFFFu, 0xFF8EE3F0u, 0xFF263B50u, true);  // Aquatic-like.
    checkHighContrastFocusPair(0xFFFFFAEFu, 0xFF3D3D3Du, 0xFF903909u, 0xFFFFF5E3u, false); // Desert-like.
}

void TestTreeSelectedRowUsesRainbowOnlyInRainbowMode()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    Tree tree;

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"General"},
        TreeItemData{.id = 2u, .text = L"Viewers"},
    });

    tree.SetModel(&model);
    tree.SetSelectedItemId(2u);
    host.SetFocusControl(&tree);

    ThemePalette rainbowTheme = MakeAnimatedTestThemePalette(true);
    rainbowTheme.rainbowMode  = true;

    TreeDebugRowVisualState state{};
    Require(tree.DebugGetRowVisualState(rainbowTheme, 1u, true, state), "tree rainbow visual test resolves the selected row state");
    Require(state.selected, "tree rainbow visual test keeps the selected row selected");
    Require(state.usesRainbow, "tree selected row uses rainbow tint when rainbow mode is enabled");
    Require(state.fillArgb != PackColorForTest(rainbowTheme.selectionFill),
            "tree rainbow visual test does not fall back to the ordinary selection fill in rainbow mode");
    Require(state.textArgb != 0u, "tree rainbow visual test resolves a legible text color");

    ThemePalette highContrastRainbowTheme = rainbowTheme;
    highContrastRainbowTheme.highContrast = true;
    Require(tree.DebugGetRowVisualState(highContrastRainbowTheme, 1u, true, state), "tree rainbow visual test resolves the high-contrast selected row state");
    Require(! state.usesRainbow, "tree selected row suppresses rainbow tint in high-contrast mode");
    Require(state.fillArgb == PackColorForTest(highContrastRainbowTheme.selectionFill),
            "tree high-contrast selected row falls back to the shared selection fill");
}

void TestTreeInactiveSelectionUsesNormalTextAndLegibleChrome()
{
    using namespace DxUi;
    Tree tree;
    MutableTreeModel model;
    model.SetVisibleItems({TreeItemData{.id = 1u, .text = L"Current document"}});
    tree.SetModel(&model);
    tree.SetSelectedItemId(1u);
    auto theme                  = MakeDefaultThemePalette(false);
    theme.rainbowMode           = false;
    theme.surfaceBackground     = D2D1::ColorF(1, 1, 1, 1);
    theme.selectionInactiveFill = D2D1::ColorF(.98f, .92f, .92f, 1);
    theme.text                  = D2D1::ColorF(0, 0, 0, 1);
    theme.selectionText         = D2D1::ColorF(0, 0, .6f, 1);
    TreeDebugRowVisualState row;
    Require(! tree.HasFocus() && tree.DebugGetRowVisualState(theme, 0u, false, row) && row.selected,
            "inactive selected Tree row resolves through its native paint resolver");
    Require(row.textArgb == 0xff000000u && row.iconArgb == 0xff000000u && row.expanderArgb == 0xff000000u,
            "inactive selected label, icon and expander use normal black ink when both black and selection blue are readable");
    theme.text = D2D1::ColorF(1, 1, 1, 1);
    Require(tree.DebugGetRowVisualState(theme, 0u, false, row) && row.textArgb == 0xff000000u && row.iconArgb == 0xff000000u && row.expanderArgb == 0xff000000u,
            "unreadable normal white ink falls back to black consistently across selected label and chrome");
    theme.highContrast          = true;
    theme.selectionInactiveFill = D2D1::ColorF(0, 0, .5f, 1);
    theme.selectionText         = D2D1::ColorF(1, 1, 1, 1);
    Require(tree.DebugGetRowVisualState(theme, 0u, false, row) && row.textArgb == 0xffffffffu && row.iconArgb == 0xffffffffu && row.expanderArgb == 0xffffffffu,
            "high contrast retains white HighlightText for the label, icon and expander");
}

void TestTreeNotifyDataChangedClearsMissingSelection()
{
    using namespace DxUi;

    Tree tree;
    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"General"},
        TreeItemData{.id = 2u, .text = L"Viewers"},
    });

    tree.SetModel(&model);
    tree.SetSelectedItemId(2u);

    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"General"},
    });
    tree.NotifyDataChanged();

    Require(! tree.GetSelectedItemId().has_value(), "tree data change clears the selection when the selected item disappears");
}

void TestTreeRightClickInvokesContextMenuForHitItem()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 120.0f));

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 10u, .text = L"General"},
        TreeItemData{.id = 20u, .text = L"Viewers"},
        TreeItemData{.id = 30u, .text = L"Themes"},
    });

    RecordingTreeDelegate delegate;
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_RBUTTONDOWN, 0, MAKELPARAM(60, 44), handled));
    Require(handled, "tree right-click is handled");
    Require(tree->GetSelectedItemId().has_value(), "tree right-click keeps a selected item");
    Require(tree->GetSelectedItemId().value() == 20u, "tree right-click selects the hit item");
    Require(delegate.selectionChangedCount == 1u, "tree right-click notifies selection change when targeting a new item");
    Require(delegate.contextMenuCount == 1u, "tree right-click invokes one context menu");
    Require(delegate.lastContextMenuItemId == 20u, "tree right-click targets the hit item");
    RequirePointNear(delegate.lastContextMenuPoint, POINT{60, 44}, "tree right-click uses the hit point as its screen anchor");
}

void TestTreeKeyboardContextMenuBringsOffscreenSelectionIntoViewBeforeAnchoring()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 120.0f));
    tree->SetRowHeightDip(28.0f);

    MutableTreeModel model;
    std::vector<TreeItemData> items;
    items.reserve(20u);
    for (uint64_t id = 1u; id <= 20u; ++id)
    {
        items.push_back(TreeItemData{.id = id, .text = L"Item " + std::to_wstring(id)});
    }
    model.SetVisibleItems(std::move(items));

    RecordingTreeDelegate delegate;
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);
    tree->SetSelectedItemId(1u);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
    host.SetFocusControl(tree);

    Require(tree->OnMouseWheel(host, D2D1::Point2F(40.0f, 60.0f), -static_cast<float>(WHEEL_DELTA), 0),
            "tree keyboard context-menu setup scrolls the selected item offscreen");
    SettleScrollMotionForTest(host, *tree);
    Require(tree->DebugGetVerticalScrollDip() > 0.5f, "tree keyboard context-menu setup has a nonzero scroll offset");

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_KEYDOWN, VK_APPS, 0, handled));
    Require(handled, "tree keyboard context menu is handled for an offscreen selection");
    Require(delegate.contextMenuCount == 1u, "tree keyboard context menu invokes the delegate once");
    Require(delegate.lastContextMenuItemId == 1u, "tree keyboard context menu targets the selected item");
    RequireFloatNear(tree->DebugGetVerticalScrollDip(), 0.0f, 0.5f, "tree keyboard context menu scrolls the selected item back into view");
    RequirePointNear(delegate.lastContextMenuPoint, POINT{16, 16}, "tree keyboard context menu anchors on the selected row after scrolling");
}

void TestTreeLayoutMetricsReserveSpaceForIconAndBadge()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    Tree tree;
    tree.SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 120.0f));

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"Plugins", .iconText = L"P", .badgeText = L"12", .hasChildren = true, .expanded = true},
    });
    tree.SetModel(&model);

    const TreeItemLayoutMetrics metrics = tree.GetItemLayoutMetrics(host, 0u);
    Require(metrics.hasExpander, "tree layout reports expander presence");
    Require(metrics.hasIcon, "tree layout reports icon presence");
    Require(metrics.hasBadge, "tree layout reports badge presence");
    RequireRectHasArea(metrics.rowRect, "tree layout row rect has area");
    RequireRectHasArea(metrics.expanderRect, "tree layout expander rect has area");
    RequireRectHasArea(metrics.iconRect, "tree layout icon rect has area");
    RequireRectHasArea(metrics.badgeRect, "tree layout badge rect has area");
    RequireRectHasArea(metrics.textRect, "tree layout text rect has area");
    Require(metrics.iconRect.left >= metrics.expanderRect.right, "tree icon rect starts after the expander");
    Require(metrics.textRect.left >= metrics.iconRect.right, "tree text rect starts after the icon rect");
    Require(metrics.textRect.right <= metrics.badgeRect.left, "tree text rect stops before the badge rect");
    Require(metrics.badgeRect.right <= 250.0f, "tree badge rect stays within the tree content width");
}

void TestTreeLayoutMetricsOmitOptionalAdornmentRectsWhenUnused()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    Tree tree;
    tree.SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 120.0f));

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"General"},
    });
    tree.SetModel(&model);

    const TreeItemLayoutMetrics metrics = tree.GetItemLayoutMetrics(host, 0u);
    Require(! metrics.hasExpander, "tree layout omits expander when there are no children");
    Require(! metrics.hasIcon, "tree layout omits icon when no icon text is provided");
    Require(! metrics.hasBadge, "tree layout omits badge when no badge text is provided");
    Require(metrics.expanderRect.right <= metrics.expanderRect.left, "tree layout leaves the expander rect empty when unused");
    Require(metrics.iconRect.right <= metrics.iconRect.left, "tree layout leaves the icon rect empty when unused");
    Require(metrics.badgeRect.right <= metrics.badgeRect.left, "tree layout leaves the badge rect empty when unused");
    RequireRectHasArea(metrics.textRect, "tree layout still reserves a text rect when optional adornments are absent");
}

void TestTreeRowMetricsClampToSegoeVariableBodyLineHeight()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    Tree tree;
    tree.SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 120.0f));
    tree.SetRowHeightDip(12.0f);

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"General"},
        TreeItemData{.id = 2u, .text = L"Viewers"},
    });
    tree.SetModel(&model);

    const TreeItemLayoutMetrics first  = tree.GetItemLayoutMetrics(host, 0u);
    const TreeItemLayoutMetrics second = tree.GetItemLayoutMetrics(host, 1u);
    RequireFloatNear(first.rowRect.bottom - first.rowRect.top,
                     kMinimumInteractiveTextRowHeightDip,
                     0.5f,
                     "tree rows clamp to the shared Segoe UI Variable body line-height minimum");
    RequireFloatNear(
        second.rowRect.top - first.rowRect.top, kMinimumInteractiveTextRowHeightDip, 0.5f, "tree hit-test row cadence follows the shared row-height minimum");
}

void TestTreeCompactDensityShrinksRowMetrics()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 160.0f));
    tree->SetRowHeightDip(30.0f);

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"General"},
        TreeItemData{.id = 2u, .text = L"Viewers"},
    });
    tree->SetModel(&model);
    host.SetRoot(std::move(root));

    ThemePalette standardTheme = MakeAnimatedTestThemePalette(false);
    standardTheme.density      = Density::Standard;
    host.SetTheme(standardTheme);
    const TreeItemLayoutMetrics standardFirst  = tree->GetItemLayoutMetrics(host, 0u);
    const TreeItemLayoutMetrics standardSecond = tree->GetItemLayoutMetrics(host, 1u);
    const float standardHeight                 = standardFirst.rowRect.bottom - standardFirst.rowRect.top;
    const float standardCadence                = standardSecond.rowRect.top - standardFirst.rowRect.top;

    ThemePalette compactTheme = standardTheme;
    compactTheme.density      = Density::Compact;
    host.SetTheme(compactTheme);
    const TreeItemLayoutMetrics compactFirst  = tree->GetItemLayoutMetrics(host, 0u);
    const TreeItemLayoutMetrics compactSecond = tree->GetItemLayoutMetrics(host, 1u);
    const float compactHeight                 = compactFirst.rowRect.bottom - compactFirst.rowRect.top;
    const float compactCadence                = compactSecond.rowRect.top - compactFirst.rowRect.top;

    Require(compactHeight + 0.5f < standardHeight, "compact tree rows shrink below standard density");
    Require(compactCadence + 0.5f < standardCadence, "compact tree hit-test cadence shrinks below standard density");
    Require(compactHeight >= kMinimumInteractiveTextRowHeightDip, "compact tree rows keep the shared text-row minimum");
}

void TestTreeHoveredClippedTextShowsFullTextTooltip()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 120.0f, 72.0f));

    const std::wstring clippedText = L"Extremely long tree item text that cannot fit in the narrow row";
    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = clippedText},
    });
    tree->SetModel(&model);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 140.0f, 96.0f));

    const D2D1_POINT_2F hoverPoint = D2D1::Point2F(32.0f, 16.0f);
    Require(tree->OnMouseMove(host, hoverPoint, 0), "tree clipped-text hover is handled");
    Require(host.HasTooltip(), "tree clipped-text hover shows a full-text tooltip");
    Require(host.GetTooltipText() == clippedText, "tree clipped-text tooltip uses the full item text");

    const auto geometryCount = tree->DebugGetTooltipGeometryCount();
    Require(geometryCount != 0u, "the first overflow tooltip checks row geometry");
    Require(tree->OnMouseMove(host, hoverPoint, 0), "tree repeated clipped-text hover remains handled");
    Require(host.GetTooltipText() == clippedText, "tree repeated clipped-text hover keeps the full item tooltip");
    Require(tree->DebugGetTooltipGeometryCount() == geometryCount, "a repeated hover reuses tooltip geometry without measuring a badge");
    model.SetVisibleItems({TreeItemData{.id = 1u, .text = clippedText, .badgeText = L"badge", .tooltipText = L"Explicit help"}});
    tree->NotifyDataChanged();
    Require(tree->OnMouseMove(host, hoverPoint, 0) && host.GetTooltipText() == L"Explicit help", "explicit tooltip survives a badge change");
    Require(tree->DebugGetTooltipGeometryCount() == geometryCount, "explicit tooltip needs neither badge nor overflow geometry");
}

// W1.6: a row's tooltip is anchored where the pointer entered the row, so moves within the row change no pixels and do
// not invalidate; crossing to the next row invalidates exactly once.
void TestTreeTooltipMovesWithinRowDoNotInvalidate()
{
    using namespace DxUi;

    WindowHost host;
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_SIZE, 0, MAKELPARAM(420, 140), handled));
    Require(handled, "host size update handled for tree tooltip invalidation");
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 420.0f, 140.0f));
    host.SetRoot(std::move(root));

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 1u, .text = L"Plugins", .tooltipText = L"First row help"},
        TreeItemData{.id = 2u, .text = L"Viewers", .tooltipText = L"Second row help"},
    });
    tree->SetModel(&model);

    const TreeItemLayoutMetrics first  = tree->GetItemLayoutMetrics(host, 0u);
    const TreeItemLayoutMetrics second = tree->GetItemLayoutMetrics(host, 1u);
    const float rowHeight              = first.rowRect.bottom - first.rowRect.top;
    const auto pointInFirstRow         = [&](size_t move) noexcept
    {
        return D2D1::Point2F(first.textRect.left + 4.0f + 3.0f * static_cast<float>(move),
                             first.rowRect.top + 1.0f + (rowHeight - 2.0f) * static_cast<float>(move) / 50.0f);
    };

    const D2D1_POINT_2F entry = pointInFirstRow(0u);
    Require(tree->OnMouseMove(host, entry, 0) && host.GetTooltipText() == L"First row help", "entering the first row shows its tooltip");
    const D2D1_RECT_F entryBounds = host.DebugGetTooltipBoundsDip();

    const uint64_t beforeMoves = host.DebugGetInvalidateCount();
    for (size_t move = 1u; move <= 50u; ++move)
        Require(tree->OnMouseMove(host, pointInFirstRow(move), 0), "a move within the first row is handled");
    const uint64_t withinRowInvalidations = host.DebugGetInvalidateCount() - beforeMoves;
    std::cerr << "    [W1.6] tree moves within one row: 50, invalidations: " << withinRowInvalidations << '\n';
    Require(withinRowInvalidations == 0u, "50 moves within one tree row cause 0 invalidations");
    Require(host.GetTooltipText() == L"First row help", "the row keeps its tooltip text");
    const D2D1_RECT_F afterMovesBounds = host.DebugGetTooltipBoundsDip();
    Require(afterMovesBounds.left == entryBounds.left && afterMovesBounds.top == entryBounds.top, "the row tooltip stays at the row-entry origin");

    const D2D1_POINT_2F nextRow   = D2D1::Point2F(second.textRect.left + 20.0f, (second.rowRect.top + second.rowRect.bottom) * 0.5f);
    const uint64_t beforeCrossing = host.DebugGetInvalidateCount();
    Require(tree->OnMouseMove(host, nextRow, 0), "crossing to the next row is handled");
    const uint64_t crossingInvalidations = host.DebugGetInvalidateCount() - beforeCrossing;
    std::cerr << "    [W1.6] tree crossing to the next row, invalidations: " << crossingInvalidations << '\n';
    Require(crossingInvalidations == 1u, "crossing to the next tree row causes exactly 1 invalidation");
    Require(host.GetTooltipText() == L"Second row help", "the next row shows its own tooltip");
    Require(host.DebugGetTooltipBoundsDip().top > entryBounds.top, "the next row's tooltip is anchored where the pointer entered that row");
}

} // namespace

void TestTreeDragReorderReportsDropAndEscapeCancels()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 160.0f));
    tree->SetReorderEnabled(true);

    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 10u, .text = L"Top"},
        TreeItemData{.id = 20u, .text = L"Middle"},
        TreeItemData{.id = 30u, .text = L"Bottom", .hasChildren = true},
    });
    RecordingTreeDelegate delegate;
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);
    host.SetRoot(std::move(root));

    const std::optional<D2D1_RECT_F> top    = tree->GetVisibleItemHitRect(0u);
    const std::optional<D2D1_RECT_F> bottom = tree->GetVisibleItemHitRect(2u);
    Require(top.has_value() && bottom.has_value(), "reorder rows have hit rectangles");
    const D2D1_POINT_2F from         = D2D1::Point2F((top->left + top->right) * 0.5f, (top->top + top->bottom) * 0.5f);
    const D2D1_POINT_2F beforeBottom = D2D1::Point2F((bottom->left + bottom->right) * 0.5f, bottom->top + 2.0f);
    Require(tree->OnMouseDown(host, from, false, 0u), "reorder drag starts on a row");
    Require(tree->OnMouseMove(host, D2D1::Point2F(from.x + 1.0f, from.y + 1.0f), 0u), "a short move stays a click");
    static_cast<void>(tree->OnMouseUp(host, D2D1::Point2F(from.x + 1.0f, from.y + 1.0f), false, 0u));
    Require(delegate.reorderCount == 0u, "a click does not reorder");

    Require(tree->OnMouseDown(host, from, false, 0u), "reorder drag starts again");
    Require(tree->OnMouseMove(host, beforeBottom, 0u), "reorder drag follows the pointer");
    Require(tree->OnKeyDown(host, VK_ESCAPE, 0u), "escape cancels a row drag");
    static_cast<void>(tree->OnMouseUp(host, beforeBottom, false, 0u));
    Require(delegate.reorderCount == 0u, "escape drops the reorder");

    Require(tree->OnMouseDown(host, from, false, 0u), "reorder drag starts for the commit");
    Require(tree->OnMouseMove(host, beforeBottom, 0u), "reorder drag reaches the target");
    static_cast<void>(tree->OnMouseUp(host, beforeBottom, false, 0u));
    Require(delegate.reorderCount == 1u, "release commits one reorder");
    Require(delegate.lastDrop.sourceId == 10u && delegate.lastDrop.targetId == 30u && delegate.lastDrop.place == TreeDropPlace::Before,
            "the drop is before the target row");

    const D2D1_POINT_2F inside = D2D1::Point2F((bottom->left + bottom->right) * 0.5f, (bottom->top + bottom->bottom) * 0.5f);
    Require(tree->OnMouseDown(host, from, false, 0u), "reorder drag starts for an inside drop");
    Require(tree->OnMouseMove(host, inside, 0u), "reorder drag enters a parent row");
    static_cast<void>(tree->OnMouseUp(host, inside, false, 0u));
    Require(delegate.reorderCount == 2u && delegate.lastDrop.place == TreeDropPlace::Inside && delegate.lastDrop.targetId == 30u,
            "the middle of a parent row drops inside it");
}

void TestTreeDragReorderRejectsItsOwnSubtreeAndFollowsModelChanges()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 220.0f));
    tree->SetReorderEnabled(true);

    const TreeItemData group{.id = 10u, .text = L"Group", .depth = 0u, .hasChildren = true, .expanded = true};
    const TreeItemData child{.id = 11u, .parentId = 10u, .text = L"Child", .depth = 1u, .hasChildren = true, .expanded = true};
    const TreeItemData grandchild{.id = 12u, .parentId = 11u, .text = L"Grandchild", .depth = 2u};
    const TreeItemData sibling{.id = 20u, .text = L"Sibling", .depth = 0u};
    MutableTreeModel model;
    model.SetVisibleItems({group, child, grandchild, sibling});
    RecordingTreeDelegate delegate;
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);
    host.SetRoot(std::move(root));
    const auto centre = [&](size_t index)
    {
        const std::optional<D2D1_RECT_F> rect = tree->GetVisibleItemHitRect(index);
        Require(rect.has_value(), "reorder rows have hit rectangles");
        return D2D1::Point2F((rect->left + rect->right) * 0.5f, (rect->top + rect->bottom) * 0.5f);
    };
    const auto drag = [&](size_t from, size_t to)
    {
        Require(tree->OnMouseDown(host, centre(from), false, 0u), "a row drag starts");
        Require(tree->OnMouseMove(host, centre(to), 0u), "the row drag follows the pointer");
        static_cast<void>(tree->OnMouseUp(host, centre(to), false, 0u));
    };

    // A drop into the dragged row's own subtree would make the row its own ancestor.
    drag(0u, 1u);
    drag(0u, 2u);
    Require(delegate.reorderCount == 0u, "drops into the dragged row's own subtree are rejected");
    drag(0u, 3u);
    Require(delegate.reorderCount == 1u && delegate.lastDrop.sourceId == 10u && delegate.lastDrop.targetId == 20u, "a drop outside the subtree reports once");
    drag(2u, 0u);
    Require(delegate.reorderCount == 2u && delegate.lastDrop.sourceId == 12u && delegate.lastDrop.targetId == 10u, "an ancestor stays a valid target");

    // Rows that move mid-drag re-resolve the dragged subtree; a removed row ends the drag without a report.
    Require(tree->OnMouseDown(host, centre(1u), false, 0u), "a child row drag starts");
    Require(tree->OnMouseMove(host, centre(3u), 0u), "the child row drag previews");
    model.SetVisibleItems({TreeItemData{.id = 30u, .text = L"Inserted", .depth = 0u}, group, child, grandchild, sibling});
    tree->NotifyDataChanged();
    Require(tree->OnMouseMove(host, centre(3u), 0u), "the drag continues over the shifted rows");
    static_cast<void>(tree->OnMouseUp(host, centre(3u), false, 0u));
    Require(delegate.reorderCount == 2u, "the shifted grandchild is still inside the dragged subtree");
    Require(tree->OnMouseDown(host, centre(2u), false, 0u), "the child row drag starts again");
    Require(tree->OnMouseMove(host, centre(4u), 0u), "the child row drag previews again");
    model.SetVisibleItems({sibling});
    tree->NotifyDataChanged();
    static_cast<void>(tree->OnMouseUp(host, centre(0u), false, 0u));
    Require(delegate.reorderCount == 2u && host.GetCapturedControl() == nullptr, "a drag whose row was removed ends without a report");
}

void TestTreeIconFontAndReorderReleaseEdgeCases()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 220.0f));
    tree->SetReorderEnabled(true);
    MutableTreeModel model;
    model.SetVisibleItems({
        TreeItemData{.id = 0u, .text = L"Zero", .iconText = L"C"},
        TreeItemData{.id = 1u, .text = L"One", .iconText = L"\xE8B7"},
        TreeItemData{.id = 2u, .text = L"Two"},
        TreeItemData{.id = 3u, .text = L"Three"},
    });
    RecordingTreeDelegate delegate;
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);
    host.SetRoot(std::move(root));

    // Like Grid: letters keep the small UI font (the icon font draws them as boxes); private-use glyphs use the icon font.
    TreeDebugRowVisualState state{};
    Require(tree->DebugGetRowVisualState(host.GetTheme(), 0u, false, state) && ! state.iconUsesIconFont, "a letter icon keeps the small text font");
    Require(tree->DebugGetRowVisualState(host.GetTheme(), 1u, false, state) && state.iconUsesIconFont, "a private-use icon glyph uses the icon font");

    const auto centre = [&](size_t index)
    {
        const std::optional<D2D1_RECT_F> rect = tree->GetVisibleItemHitRect(index);
        Require(rect.has_value(), "reorder rows have hit rectangles");
        return D2D1::Point2F((rect->left + rect->right) * 0.5f, (rect->top + rect->bottom) * 0.5f);
    };
    // Model id 0 is an ordinary row, and the release point (not the last move) decides the drop.
    Require(tree->OnMouseDown(host, centre(0u), false, 0u), "the id 0 row drag starts");
    Require(tree->OnMouseMove(host, centre(2u), 0u), "the id 0 row drag moves");
    Require(tree->OnMouseUp(host, centre(3u), false, 0u), "a finished drag reports the release handled");
    Require(delegate.reorderCount == 1u && delegate.lastDrop.sourceId == 0u && delegate.lastDrop.targetId == 3u,
            "the id 0 row drops on the row under the release point");

    // A second button cancels the drag; the left release that follows reports nothing.
    Require(tree->OnMouseDown(host, centre(3u), false, 0u), "another drag starts");
    Require(tree->OnMouseMove(host, centre(1u), 0u), "the drag moves");
    static_cast<void>(tree->OnMouseDown(host, centre(1u), true, 0u));
    Require(host.GetCapturedControl() == nullptr, "a right press releases the drag capture");
    static_cast<void>(tree->OnMouseUp(host, centre(1u), false, 0u));
    Require(delegate.reorderCount == 1u, "the canceled drag reports nothing");

    // A click that never becomes a drag is not a handled drag.
    Require(tree->OnMouseDown(host, centre(2u), false, 0u), "a click presses a row");
    Require(! tree->OnMouseUp(host, centre(2u), false, 0u) && delegate.reorderCount == 1u, "a click without a drag is not reported as a handled drag");
}

namespace
{
// Two groups among loose rows: the visible rows are ids 1 to 7 in that order, so a range crosses a group boundary.
[[nodiscard]] std::vector<DxUi::TreeItemData> GroupedTreeItems()
{
    using namespace DxUi;
    return {
        TreeItemData{.id = 1u, .text = L"Group A", .depth = 0u, .hasChildren = true, .expanded = true},
        TreeItemData{.id = 2u, .parentId = 1u, .text = L"A one", .depth = 1u},
        TreeItemData{.id = 3u, .parentId = 1u, .text = L"A two", .depth = 1u},
        TreeItemData{.id = 4u, .text = L"Group B", .depth = 0u, .hasChildren = true, .expanded = true},
        TreeItemData{.id = 5u, .parentId = 4u, .text = L"B one", .depth = 1u},
        TreeItemData{.id = 6u, .text = L"Loose", .depth = 0u},
        TreeItemData{.id = 7u, .text = L"Other", .depth = 0u},
    };
}

// A tree in a host whose delegate records every callback and reads the tree from inside it. Pointer input goes straight to
// the tree, so clicking one row twice is never taken for a double-click.
class TreeSelectionFixture final
{
public:
    // `multiSelect` enables or disables multi-select; none leaves a tree as `Tree` constructs it, which is how a test of the
    // default sees it.
    explicit TreeSelectionFixture(std::vector<DxUi::TreeItemData> items, std::optional<bool> multiSelect = true, bool reorder = false, float heightDip = 260.0f)
    {
        EnableMotionForTest(host);
        auto root = std::make_unique<DxUi::Panel>();
        tree      = root->AddChild<DxUi::Tree>();
        tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, heightDip));
        model.SetVisibleItems(std::move(items));
        tree->SetModel(&model);
        tree->SetDelegate(&delegate);
        if (multiSelect.has_value())
        {
            tree->SetMultiSelectEnabled(multiSelect.value());
        }
        tree->SetReorderEnabled(reorder);
        delegate.observedTree = tree;
        host.SetRoot(std::move(root));
        static_cast<DxUi::Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, heightDip + 20.0f));
    }

    TreeSelectionFixture(const TreeSelectionFixture&)            = delete;
    TreeSelectionFixture& operator=(const TreeSelectionFixture&) = delete;
    TreeSelectionFixture(TreeSelectionFixture&&)                 = delete;
    TreeSelectionFixture& operator=(TreeSelectionFixture&&)      = delete;

    [[nodiscard]] D2D1_POINT_2F RowPoint(size_t visibleIndex, float fractionDown = 0.5f) const
    {
        const std::optional<D2D1_RECT_F> rect = tree->GetVisibleItemHitRect(visibleIndex);
        Require(rect.has_value(), "the row has a hit rectangle");
        return D2D1::Point2F((rect->left + rect->right) * 0.5f, rect->top + ((rect->bottom - rect->top) * fractionDown));
    }

    void Press(size_t visibleIndex, UINT modifiers = 0u)
    {
        Require(tree->OnMouseDown(host, RowPoint(visibleIndex), false, modifiers), "pressing a row is handled");
    }

    void Release(size_t visibleIndex, UINT modifiers = 0u)
    {
        static_cast<void>(tree->OnMouseUp(host, RowPoint(visibleIndex), false, modifiers));
    }

    void Click(size_t visibleIndex, UINT modifiers = 0u)
    {
        Press(visibleIndex, modifiers);
        Release(visibleIndex, modifiers);
    }

    bool Key(UINT virtualKey, UINT modifiers = 0u)
    {
        return tree->OnKeyDown(host, virtualKey, modifiers);
    }

    [[nodiscard]] TreeIds Selected() const
    {
        return tree->GetSelectedItemIds();
    }

    DxUi::WindowHost host;
    MutableTreeModel model;
    RecordingTreeDelegate delegate;
    DxUi::Tree* tree = nullptr;
};

void TestTreeSingleClickReleaseRevalidatesSelectionCallbackRefresh()
{
    using namespace DxUi;
    class RefreshingDelegate final : public ITreeDelegate
    {
    public:
        RefreshingDelegate(Tree& tree, MutableTreeModel& model, bool removeTarget) noexcept : _tree(tree), _model(model), _removeTarget(removeTarget)
        {
        }
        RefreshingDelegate(const RefreshingDelegate&)            = delete;
        RefreshingDelegate& operator=(const RefreshingDelegate&) = delete;
        RefreshingDelegate(RefreshingDelegate&&)                 = delete;
        RefreshingDelegate& operator=(RefreshingDelegate&&)      = delete;
        void OnTreeSelectionSetChanged(std::span<const uint64_t>) override
        {
            if (! armed)
                return;
            armed = false;
            ++refreshes;
            if (_removeTarget)
            {
                auto rows = FlatTreeItems(5u);
                std::erase_if(rows, [](const auto& row) { return row.id == 3u; });
                _model.SetVisibleItems(std::move(rows));
            }
            _tree.NotifyDataChanged();
        }
        void OnTreeItemInvoked(uint64_t id) override
        {
            ++invocations;
            invokedId = id;
        }
        bool armed         = false;
        unsigned refreshes = 0u, invocations = 0u;
        uint64_t invokedId = 0u;

    private:
        Tree& _tree;
        MutableTreeModel& _model;
        bool _removeTarget;
    };
    for (const bool removeTarget : {false, true})
    {
        TreeSelectionFixture fixture(FlatTreeItems(5u), true, true);
        auto& tree = *fixture.tree;
        RefreshingDelegate delegate(tree, fixture.model, removeTarget);
        tree.SetDelegate(&delegate);
        tree.SetInvokeOnSingleClick(true);
        const std::array<uint64_t, 2u> selection{2u, 3u};
        tree.SetSelectedItemIds(selection);
        const auto point = fixture.RowPoint(2u);
        delegate.armed   = true;
        Require(tree.OnMouseDown(fixture.host, point, false, 0u), "press a selected row with reorder and single-click invocation enabled");
        Require(delegate.refreshes == 0u && fixture.host.GetCapturedControl() == &tree, "the press retains the full selection and owns capture until release");
        RequireTreeIds(fixture.Selected(), {2u, 3u}, "the press leaves the multi-selection intact");
        static_cast<void>(tree.OnMouseUp(fixture.host, point, false, 0u));
        Require(delegate.refreshes == 1u && fixture.host.GetCapturedControl() == nullptr,
                "release collapses the selection, invokes the callback once and clears capture");
        if (removeTarget)
        {
            Require(delegate.invocations == 0u && ! tree.IsItemSelected(3u), "a row removed by the collapse callback cannot be invoked");
        }
        else
        {
            RequireTreeIds(fixture.Selected(), {3u}, "selection collapses to the retained target");
            Require(delegate.invocations == 1u && delegate.invokedId == 3u, "a retained stable target is invoked exactly once after refresh");
        }
    }
}
void TestTreeSingleClickInvokeIsOptInAndLeavesExpanderAndEnterSemanticsIntact()
{
    using namespace DxUi;

    TreeSelectionFixture fixture(
        {TreeItemData{.id = 10u, .text = L"Folder", .hasChildren = true, .expanded = false}, TreeItemData{.id = 20u, .text = L"File", .depth = 1u}});
    fixture.tree->SetInvokeOnSingleClick(true);
    const std::optional<D2D1_RECT_F> folderRow = fixture.tree->GetVisibleItemHitRect(0u);
    Require(folderRow.has_value(), "the folder row has a hit rectangle");
    const TreeItemLayoutMetrics metrics = fixture.tree->GetItemLayoutMetrics(fixture.host, 0u);
    const D2D1_POINT_2F folderTextPoint = D2D1::Point2F(metrics.expanderRect.right + 6.0f, (folderRow->top + folderRow->bottom) * 0.5f);
    Require(fixture.tree->OnMouseDown(fixture.host, folderTextPoint, false, 0u), "pressing a folder row is handled");
    static_cast<void>(fixture.tree->OnMouseUp(fixture.host, folderTextPoint, false, 0u));
    Require(fixture.delegate.invokedCount == 1u && fixture.delegate.lastInvokedItemId == 10u,
            "single-click mode invokes a row with children so consumers can use it as navigation");

    Require(fixture.tree->OnMouseDown(fixture.host, folderTextPoint, false, 0u), "a second folder press is handled");
    static_cast<void>(fixture.tree->OnMouseUp(fixture.host, D2D1::Point2F(280.0f, 280.0f), false, 0u));
    Require(fixture.delegate.invokedCount == 1u, "release outside the tree cancels single-click invocation");
    static_cast<void>(fixture.tree->OnMouseUp(fixture.host, folderTextPoint, false, 0u));
    Require(fixture.delegate.invokedCount == 1u, "a later release cannot reuse a cancelled click candidate");

    const D2D1_POINT_2F expanderPoint =
        D2D1::Point2F((metrics.expanderRect.left + metrics.expanderRect.right) * 0.5f, (metrics.expanderRect.top + metrics.expanderRect.bottom) * 0.5f);
    Require(fixture.tree->OnMouseDown(fixture.host, expanderPoint, false, 0u), "pressing the expander is handled");
    static_cast<void>(fixture.tree->OnMouseUp(fixture.host, expanderPoint, false, 0u));
    Require(fixture.delegate.invokedCount == 1u, "expander clicks do not invoke the row");

    Require(fixture.Key(VK_SPACE) && fixture.delegate.invokedCount == 1u, "single-click mode reserves keyboard invocation for Enter");
    Require(fixture.Key(VK_RETURN) && fixture.delegate.invokedCount == 2u && fixture.delegate.lastInvokedItemId == 10u,
            "Enter invokes the focused row in single-click mode");
    const D2D1_POINT_2F filePoint = fixture.RowPoint(1u);
    Require(fixture.tree->OnMouseDown(fixture.host, filePoint, false, 0u), "pressing a leaf row is handled");
    static_cast<void>(fixture.tree->OnMouseUp(fixture.host, filePoint, false, 0u));
    Require(fixture.delegate.invokedCount == 3u && fixture.delegate.lastInvokedItemId == 20u, "a leaf row invokes on its completed single click");
    Require(fixture.tree->OnMouseDoubleClick(fixture.host, filePoint, false, 0u), "a leaf double-click remains handled");
    Require(fixture.delegate.invokedCount == 3u, "the double-click message does not invoke a leaf a second time");
    for (const UINT modifier : {static_cast<UINT>(MK_CONTROL), static_cast<UINT>(MK_SHIFT)})
    {
        Require(fixture.tree->OnMouseDown(fixture.host, filePoint, false, modifier), "modified row press is handled");
        static_cast<void>(fixture.tree->OnMouseUp(fixture.host, filePoint, false, modifier));
    }
    Require(fixture.delegate.invokedCount == 3u, "Ctrl and Shift selection gestures do not invoke");
}

void TestTreeMultiSelectIsOptInAndSingleSelectIsUnchanged()
{
    using namespace DxUi;

    TreeSelectionFixture fixture(FlatTreeItems(6u), std::nullopt);
    Tree& tree                 = *fixture.tree;
    RecordingTreeDelegate& log = fixture.delegate;
    Require(! tree.MultiSelectEnabled(), "a tree selects one item until multi-select is enabled");
    Require(tree.GetSelectedItemIds().empty() && ! tree.GetSelectedItemId().has_value(), "a new tree selects nothing");

    // Modifiers change nothing while it is off: every click selects its row alone, as it always did.
    fixture.Click(1u);
    fixture.Click(3u, MK_CONTROL);
    RequireTreeIds(fixture.Selected(), {4u}, "Ctrl+click without multi-select");
    fixture.Click(5u, MK_SHIFT);
    RequireTreeIds(fixture.Selected(), {6u}, "Shift+click without multi-select");
    Require(! tree.IsItemSelected(4u) && tree.IsItemSelected(6u), "a single selection names its one item");
    Require(log.selectionChangedCount == 3u, "each click reports its selected primary");
    Require(log.selectionSetChangedCount == 3u && log.lastSelectionSet == std::vector<uint64_t>{6u},
            "the set callback reports each changed single-select membership");

    // Shift and Ctrl with a movement key move focus and single selection together. Ctrl+Space toggles the optional single
    // membership and leaves focus in place; Ctrl+A remains unavailable without multi-select.
    Require(fixture.Key(VK_UP, MK_SHIFT), "Shift+Up moves a single selection");
    RequireTreeIds(fixture.Selected(), {5u}, "Shift+Up without multi-select");
    Require(fixture.Key(VK_DOWN, MK_CONTROL), "Ctrl+Down moves a single selection");
    RequireTreeIds(fixture.Selected(), {6u}, "Ctrl+Down without multi-select");
    Require(! fixture.Key('A', MK_CONTROL) && ! tree.OnSelectAll(fixture.host), "Ctrl+A selects nothing without multi-select");
    RequireTreeIds(fixture.Selected(), {6u}, "Ctrl+A without multi-select");
    Require(fixture.Key(VK_SPACE, MK_CONTROL) && log.invokedCount == 0u, "Ctrl+Space toggles instead of invoking the item");
    RequireTreeIds(fixture.Selected(), {}, "Ctrl+Space clears the optional single selection");
    Require(! tree.GetSelectedItemId().has_value() && tree.GetFocusedItemId() == 6u, "clearing membership preserves the focused item");
    Require(log.selectionSetChangedCount == 6u, "Ctrl+Space reports the changed single-select membership");

    // The setters and requests keep their single meaning.
    Require(tree.RequestRemoveVisibleItemFromSelection(5u), "removing absent membership is idempotent without multi-select");
    Require(tree.RequestAddVisibleItemToSelection(0u), "adding selects the item without multi-select");
    RequireTreeIds(fixture.Selected(), {1u}, "Add without multi-select");
    const size_t selectionCallbacksBeforeSetters = log.selectionSetChangedCount;
    tree.SetSelectedItemIds(std::vector<uint64_t>{2u, 3u});
    RequireTreeIds(fixture.Selected(), {3u}, "a list of ids selects its last visible item without multi-select");
    tree.SetSelectedItemIds({});
    Require(fixture.Selected().empty() && ! tree.GetSelectedItemId().has_value(), "an empty list clears the selection");
    Require(log.selectionSetChangedCount == selectionCallbacksBeforeSetters, "the public setters stay silent in single-select mode");

    // Ctrl+Space is a command in both selection modes; the unmodified space character remains typeahead.
    TreeSelectionFixture spaced({TreeItemData{.id = 1u, .text = L" Leading space"}, TreeItemData{.id = 2u, .text = L"Beta"}}, std::nullopt);
    spaced.tree->SetSelectedItemId(2u);
    Require(! spaced.tree->OnChar(spaced.host, L' ', MK_CONTROL), "the Ctrl+Space character is not typeahead without multi-select");
    RequireTreeIds(spaced.Selected(), {2u}, "the Ctrl+Space character leaves the selection alone");
    Require(spaced.tree->OnChar(spaced.host, L' ', 0u), "an unmodified space remains typeahead without multi-select");
    RequireTreeIds(spaced.Selected(), {1u}, "plain typeahead selected the row that starts with a space");
}

void TestTreeCtrlAndShiftClickBuildTheSelectionInVisibleOrder()
{
    using namespace DxUi;

    TreeSelectionFixture fixture(GroupedTreeItems());
    Tree& tree                 = *fixture.tree;
    RecordingTreeDelegate& log = fixture.delegate;

    // A plain click selects one row and is the anchor.
    fixture.Click(1u);
    RequireTreeIds(fixture.Selected(), {2u}, "plain click");
    Require(log.selectionChangedCount == 1u && log.lastSelectedItemId == 2u, "a plain click reports its selected primary");
    Require(log.selectionSetChangedCount == 1u, "a plain click changes the selection set once");
    RequireTreeIds(log.lastSelectionSet, {2u}, "the set callback of a plain click");
    Require(fixture.host.GetFocusControl() == &tree, "a click focuses the tree");

    // Ctrl+click toggles one row and leaves the others; the set keeps the model's order, whichever row joins last.
    fixture.Click(3u, MK_CONTROL);
    RequireTreeIds(fixture.Selected(), {2u, 4u}, "Ctrl+click adds a row");
    fixture.Click(5u, MK_CONTROL);
    RequireTreeIds(fixture.Selected(), {2u, 4u, 6u}, "Ctrl+click adds another row");
    fixture.Click(0u, MK_CONTROL);
    RequireTreeIds(fixture.Selected(), {1u, 2u, 4u, 6u}, "a row added above the others keeps the model's order");
    fixture.Click(3u, MK_CONTROL);
    RequireTreeIds(fixture.Selected(), {1u, 2u, 6u}, "Ctrl+click on a selected row removes it");
    Require(! tree.IsItemSelected(4u) && tree.GetFocusedItemId() == 4u, "the row Ctrl+click removed remains focused but not selected");
    fixture.Click(0u, MK_CONTROL);
    RequireTreeIds(fixture.Selected(), {2u, 6u}, "Ctrl+click removes the first row");
    RequireTreeIds(log.lastSelectionSet, {2u, 6u}, "the set callback names the selection after the toggle");
    Require(log.selectionSetChangedCount == 6u, "each toggle changed the set once");

    // Each Ctrl+click moves the range anchor to its touched row, including a row it deselects. The last Ctrl+click above
    // touched id 1, so Shift selects the range from id 1 to the endpoint and drops rows outside it.
    fixture.Click(4u, MK_SHIFT);
    RequireTreeIds(fixture.Selected(), {1u, 2u, 3u, 4u, 5u}, "Shift+click extends from the last Ctrl-touched row across a group boundary");
    Require(log.selectionSetChangedCount == 7u, "the range reports its changed membership once");
    Require(tree.GetFocusedItemId() == 5u, "the clicked row of a range is focused");
    fixture.Click(0u, MK_SHIFT);
    RequireTreeIds(fixture.Selected(), {1u}, "Shift+click at the anchor selects its one-row range");
    Require(log.selectionSetChangedCount == 8u, "shrinking the range reports its changed membership once");
    RequireTreeIds(log.lastSelectionSet, {1u}, "the set callback of the one-row range at its anchor");

    // A plain click collapses the selection to its row.
    fixture.Click(6u);
    RequireTreeIds(fixture.Selected(), {7u}, "plain click after a range");
    fixture.Click(5u, MK_SHIFT);
    RequireTreeIds(fixture.Selected(), {6u, 7u}, "the plain click moved the anchor");

    // Clicking the one selected row again changes neither membership nor its membership callback.
    fixture.Click(6u);
    const size_t setChangesBefore     = log.selectionSetChangedCount;
    const size_t primaryChangesBefore = log.selectionChangedCount;
    const size_t focusChangesBefore   = log.focusChangedCount;
    fixture.Click(6u);
    RequireTreeIds(fixture.Selected(), {7u}, "the same row clicked again");
    Require(log.selectionSetChangedCount == setChangesBefore, "an unchanged selection is not reported again");
    Require(log.selectionChangedCount == primaryChangesBefore && log.focusChangedCount == focusChangesBefore,
            "a click on the already selected row changes neither primary nor focus");

    // Shift+click with no anchor takes the focused row as one.
    TreeSelectionFixture unanchored(FlatTreeItems(5u));
    unanchored.tree->SetFocusedItemId(2u);
    unanchored.Click(3u, MK_SHIFT);
    RequireTreeIds(unanchored.Selected(), {2u, 3u, 4u}, "Shift+click extends from the focused row when nothing is selected");
}

// The host delivers Ctrl and Shift with the press (MK_CONTROL, MK_SHIFT), so the gesture reaches the tree from a message.
void TestTreeCtrlAndShiftClickThroughTheHostMessages()
{
    using namespace DxUi;

    TreeSelectionFixture fixture(FlatTreeItems(6u));
    const auto post = [&](UINT message, size_t visibleIndex, WPARAM flags)
    {
        const D2D1_POINT_2F point = fixture.RowPoint(visibleIndex);
        bool handled              = false;
        static_cast<void>(fixture.host.HandleMessage(nullptr, message, flags, MAKELPARAM(static_cast<int>(point.x), static_cast<int>(point.y)), handled));
        Require(handled, "the host handles the pointer message");
    };
    const auto click = [&](size_t visibleIndex, WPARAM flags)
    {
        post(WM_LBUTTONDOWN, visibleIndex, MK_LBUTTON | flags);
        post(WM_LBUTTONUP, visibleIndex, flags);
    };
    click(1u, 0u);
    click(3u, MK_CONTROL);
    click(5u, MK_CONTROL);
    RequireTreeIds(fixture.Selected(), {2u, 4u, 6u}, "host Ctrl+click");
    click(2u, MK_SHIFT);
    RequireTreeIds(fixture.Selected(), {3u, 4u, 5u, 6u}, "host Shift+click extends from the last Ctrl-touched row");
    Require(fixture.delegate.selectionSetChangedCount == 4u, "each host gesture reached the tree once");
}

void TestTreeMultiRowDragRejectsEverySelectedSubtree()
{
    using namespace DxUi;
    TreeSelectionFixture fixture({TreeItemData{.id = 10u, .text = L"First", .hasChildren = true, .expanded = true},
                                  TreeItemData{.id = 11u, .parentId = 10u, .text = L"Child", .depth = 1u},
                                  TreeItemData{.id = 20u, .text = L"Second", .hasChildren = true, .expanded = true},
                                  TreeItemData{.id = 21u, .parentId = 20u, .text = L"Other child", .depth = 1u},
                                  TreeItemData{.id = 30u, .text = L"Outside"}},
                                 true,
                                 true);
    fixture.tree->SetSelectedItemIds(std::vector<uint64_t>{10u, 20u});
    const auto drag = [&](size_t target)
    {
        Require(fixture.tree->OnMouseDown(fixture.host, fixture.RowPoint(0u), false, 0u), "selected row starts a drag");
        Require(fixture.tree->OnMouseMove(fixture.host, fixture.RowPoint(target), 0u), "drag reaches target");
        static_cast<void>(fixture.tree->OnMouseUp(fixture.host, fixture.RowPoint(target), false, 0u));
    };
    drag(2u);
    drag(3u);
    Require(fixture.delegate.reorderCount == 0u, "another selected row and its subtree reject the entire moving selection");
    drag(4u);
    Require(fixture.delegate.reorderCount == 1u, "a target outside every selected subtree remains usable");
}

void TestTreeKeyboardExtendsTogglesAndSelectsAll()
{
    using namespace DxUi;

    TreeSelectionFixture fixture(FlatTreeItems(9u));
    Tree& tree                 = *fixture.tree;
    RecordingTreeDelegate& log = fixture.delegate;
    fixture.Click(2u);
    RequireTreeIds(fixture.Selected(), {3u}, "the click that starts the keyboard run");

    // Shift with a movement key extends from the anchor, and follows the focus back across it.
    Require(fixture.Key(VK_DOWN, MK_SHIFT), "Shift+Down is handled");
    RequireTreeIds(fixture.Selected(), {3u, 4u}, "Shift+Down");
    Require(fixture.Key(VK_DOWN, MK_SHIFT), "Shift+Down again is handled");
    RequireTreeIds(fixture.Selected(), {3u, 4u, 5u}, "Shift+Down twice");
    Require(fixture.Key(VK_UP, MK_SHIFT), "Shift+Up is handled");
    RequireTreeIds(fixture.Selected(), {3u, 4u}, "Shift+Up shrinks the range");
    Require(fixture.Key(VK_UP, MK_SHIFT) && fixture.Key(VK_UP, MK_SHIFT), "Shift+Up twice is handled");
    RequireTreeIds(fixture.Selected(), {2u, 3u}, "Shift+Up reaches past the anchor");
    Require(fixture.Key(VK_UP, MK_SHIFT), "Shift+Up a last time is handled");
    RequireTreeIds(fixture.Selected(), {1u, 2u, 3u}, "Shift+Up extends upward from the anchor");
    Require(tree.GetFocusedItemId() == 1u, "the focus is at the moving end of the range");

    // Ctrl with a movement key moves the focus alone, and Ctrl+Space toggles the row it reached.
    const size_t setChangesBeforeFocus = log.selectionSetChangedCount;
    for (int step = 0; step < 4; ++step)
    {
        Require(fixture.Key(VK_DOWN, MK_CONTROL), "Ctrl+Down is handled");
    }
    RequireTreeIds(fixture.Selected(), {1u, 2u, 3u}, "Ctrl+Down moves no selection");
    Require(tree.GetFocusedItemId() == 5u && ! tree.IsItemSelected(5u), "Ctrl+Down left the focus on a row outside the selection");
    Require(log.selectionSetChangedCount == setChangesBeforeFocus, "moving the focus alone does not change the set");
    Require(fixture.Key(VK_SPACE, MK_CONTROL), "Ctrl+Space is handled");
    RequireTreeIds(fixture.Selected(), {1u, 2u, 3u, 5u}, "Ctrl+Space adds the focused row");
    Require(log.invokedCount == 0u, "Ctrl+Space toggles instead of invoking");
    Require(fixture.Key(VK_SPACE, MK_CONTROL), "Ctrl+Space a second time is handled");
    RequireTreeIds(fixture.Selected(), {1u, 2u, 3u}, "Ctrl+Space removes the focused row");
    Require(fixture.Key(VK_SPACE) && log.invokedCount == 1u && log.lastInvokedItemId == 5u, "plain Space still invokes the focused row");
    RequireTreeIds(fixture.Selected(), {1u, 2u, 3u}, "Space leaves the selection alone");

    // Shift with Home, End and Page Down extends from the last Ctrl+Space-touched row, id 5.
    Require(fixture.Key(VK_END, MK_SHIFT), "Shift+End is handled");
    RequireTreeIds(fixture.Selected(), {5u, 6u, 7u, 8u, 9u}, "Shift+End extends from the last Ctrl+Space-touched row");
    Require(fixture.Key(VK_HOME, MK_SHIFT), "Shift+Home is handled");
    RequireTreeIds(fixture.Selected(), {1u, 2u, 3u, 4u, 5u}, "Shift+Home returns to that anchor");

    // Ctrl+A selects every visible row and keeps the focused one, which the delegate already knew.
    const size_t focusChangesBeforeAll  = log.focusChangedCount;
    const size_t selectionSetsBeforeAll = log.selectionSetChangedCount;
    Require(fixture.Key('A', MK_CONTROL), "Ctrl+A is handled");
    RequireTreeIds(fixture.Selected(), {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u}, "Ctrl+A");
    Require(tree.GetFocusedItemId() == 1u && log.focusChangedCount == focusChangesBeforeAll, "Ctrl+A moves no focus");
    Require(log.selectionSetChangedCount == selectionSetsBeforeAll + 1u, "Ctrl+A reports its membership change once");
    RequireTreeIds(log.lastSelectionSet, {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u}, "the set callback of Ctrl+A");
    const size_t setChangesAfterAll = log.selectionSetChangedCount;
    Require(tree.OnSelectAll(fixture.host), "selecting everything twice is handled");
    Require(log.selectionSetChangedCount == setChangesAfterAll, "selecting everything again reports no change");

    // A movement key without a modifier collapses to the row it reaches, like Grid, and typeahead does too.
    Require(fixture.Key(VK_DOWN), "plain Down is handled");
    RequireTreeIds(fixture.Selected(), {2u}, "plain Down collapses the selection");
    Require(fixture.Key(VK_HOME, MK_CONTROL), "Ctrl+Home is handled");
    RequireTreeIds(fixture.Selected(), {2u}, "Ctrl+Home moves no selection");
    Require(tree.GetFocusedItemId() == 1u, "Ctrl+Home moved the focus");
    Require(fixture.Key(VK_NEXT, MK_SHIFT), "Shift+Page Down is handled");
    RequireTreeIds(fixture.Selected(), {2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u}, "Shift+Page Down extends from the anchor by a page");
    Require(tree.OnChar(fixture.host, L'r', 0u), "typeahead is handled");
    RequireTreeIds(fixture.Selected(), {1u}, "typeahead collapses the selection to its match");
    Require(! tree.OnChar(fixture.host, L' ', MK_CONTROL), "the Ctrl+Space character is not typeahead");
    RequireTreeIds(fixture.Selected(), {1u}, "the Ctrl+Space character selected nothing");

    // A row that starts with a space would be found by that character, which is what this keeps out of typeahead.
    TreeSelectionFixture spaced({TreeItemData{.id = 1u, .text = L" Leading space"}, TreeItemData{.id = 2u, .text = L"Beta"}});
    spaced.tree->SetFocusedItemId(2u);
    Require(! spaced.tree->OnChar(spaced.host, L' ', MK_CONTROL), "a Ctrl+Space character is not typeahead in single-select mode");
    Require(spaced.Selected().empty() && spaced.tree->GetFocusedItemId() == 2u, "the Ctrl+Space character moved nothing");
    Require(spaced.tree->OnChar(spaced.host, L' ', 0u), "a space without Ctrl is typeahead");
    RequireTreeIds(spaced.Selected(), {1u}, "typeahead selected the row that starts with a space");
}

// The host keeps Shift and Ctrl as the state of the key messages it saw, and gives it to the focused tree with every key.
void TestTreeKeyboardGesturesThroughTheHostMessages()
{
    using namespace DxUi;

    TreeSelectionFixture fixture(FlatTreeItems(8u));
    fixture.host.SetFocusControl(fixture.tree);
    const auto key = [&](UINT message, WPARAM virtualKey)
    {
        bool handled = false;
        static_cast<void>(fixture.host.HandleMessage(nullptr, message, virtualKey, 0, handled));
        if (message == WM_KEYDOWN)
        {
            const bool modifier = virtualKey == VK_SHIFT || virtualKey == VK_CONTROL;
            Require(handled != modifier, "navigation actions are consumed while modifier-only messages retain application fallback");
        }
    };
    fixture.Click(1u);
    RequireTreeIds(fixture.Selected(), {2u}, "the click that starts the key messages");

    key(WM_KEYDOWN, VK_SHIFT);
    key(WM_KEYDOWN, VK_DOWN);
    key(WM_KEYDOWN, VK_DOWN);
    key(WM_KEYUP, VK_SHIFT);
    RequireTreeIds(fixture.Selected(), {2u, 3u, 4u}, "Shift held through two Down messages");

    key(WM_KEYDOWN, VK_CONTROL);
    key(WM_KEYDOWN, VK_DOWN);
    key(WM_KEYDOWN, VK_DOWN);
    RequireTreeIds(fixture.Selected(), {2u, 3u, 4u}, "Ctrl held through two Down messages moves the focus alone");
    key(WM_KEYDOWN, VK_SPACE);
    bool handled = false;
    static_cast<void>(fixture.host.HandleMessage(nullptr, WM_CHAR, L' ', 0, handled));
    RequireTreeIds(fixture.Selected(), {2u, 3u, 4u, 6u}, "Ctrl+Space toggles the focused row, and its space character is not typeahead");
    key(WM_KEYDOWN, 'A');
    RequireTreeIds(fixture.Selected(), {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u}, "Ctrl+A selects every row");
    key(WM_KEYUP, VK_CONTROL);

    key(WM_KEYDOWN, VK_UP);
    RequireTreeIds(fixture.Selected(), {5u}, "a key after the modifier was released selects one row");
    Require(fixture.delegate.invokedCount == 0u, "no key of the run invoked a row");
}

void TestTreeKeyboardGesturesStartFromTheFirstRowWhenNothingIsFocused()
{
    using namespace DxUi;

    {
        TreeSelectionFixture fixture(FlatTreeItems(5u));
        Require(fixture.Key(VK_SPACE, MK_CONTROL), "Ctrl+Space is handled on a tree that has no focused row");
        RequireTreeIds(fixture.Selected(), {1u}, "Ctrl+Space selects the first row");
        Require(fixture.tree->GetFocusedItemId() == 1u, "Ctrl+Space focuses the first row");
    }
    {
        TreeSelectionFixture fixture(FlatTreeItems(5u));
        Require(fixture.Key(VK_DOWN, MK_SHIFT), "Shift+Down is handled on a tree that has no focused row");
        RequireTreeIds(fixture.Selected(), {1u, 2u}, "Shift+Down starts its range at the first row");
    }
    {
        TreeSelectionFixture fixture(FlatTreeItems(5u));
        Require(fixture.Key(VK_DOWN, MK_CONTROL), "Ctrl+Down is handled on a tree that has no focused row");
        Require(fixture.Selected().empty() && fixture.tree->GetFocusedItemId() == 2u, "Ctrl+Down selects nothing");
        Require(fixture.Key('A', MK_CONTROL), "Ctrl+A is handled on a tree that has a focused row but no selection");
        Require(fixture.Selected().size() == 5u && fixture.tree->GetFocusedItemId() == 2u, "Ctrl+A keeps the focused row");
    }
    {
        TreeSelectionFixture fixture(FlatTreeItems(5u));
        Require(fixture.Key('A', MK_CONTROL), "Ctrl+A is handled on a tree that has nothing focused");
        Require(fixture.Selected().size() == 5u && fixture.tree->GetFocusedItemId() == 1u, "Ctrl+A focuses the first row");
        Require(fixture.delegate.callOrder == "PS", "the delegate hears of the focus it was given and of the selection, in that order");
    }
}

void TestTreeUnhandledKeysLeaveAnEmptySelectionAlone()
{
    using namespace DxUi;
    for (const bool multiSelect : {false, true})
    {
        TreeSelectionFixture fixture(FlatTreeItems(5u));
        fixture.tree->SetMultiSelectEnabled(multiSelect);
        for (const UINT key : {UINT{VK_TAB}, UINT{VK_SHIFT}, UINT{VK_CONTROL}, UINT{VK_MENU}, UINT{VK_ESCAPE}, UINT{VK_F5}})
        {
            Require(! fixture.Key(key), "an unhandled key remains available to the host");
            Require(fixture.Selected().empty() && ! fixture.tree->GetFocusedItemId().has_value(), "an unhandled key does not select or focus the first row");
            Require(fixture.delegate.callOrder.empty(), "an unhandled key does not notify a selection change");
        }
    }
}

void TestTreePointerRechecksTheModelAfterFocusCallbacks()
{
    for (const bool doubleClick : {false, true})
    {
        TreeSelectionFixture fixture(FlatTreeItems(5u));
        const auto point = fixture.RowPoint(2u);
        fixture.host.SetOnFocusChanged([&](DxUi::Control* focused)
        {
            if (focused == fixture.tree)
                fixture.tree->SetModel(nullptr);
        });
        const bool handled =
            doubleClick ? fixture.tree->OnMouseDoubleClick(fixture.host, point, false, 0u) : fixture.tree->OnMouseDown(fixture.host, point, false, 0u);
        Require(handled && fixture.tree->GetModel() == nullptr, "the pointer focus callback may clear the model");
        Require(fixture.delegate.callOrder.empty(), "a removed model receives no stale pointer selection");
    }
}

// Left and Right move between a group and its rows, or expand and collapse the focused group. Moving follows the rules of
// every other movement key; expanding and collapsing never touch the selection, whatever modifier is held.
void TestTreeGroupKeysFollowTheModifierRulesAndLeaveTheSelectionWhenTheyExpand()
{
    using namespace DxUi;

    TreeSelectionFixture fixture(GroupedTreeItems());
    Tree& tree                 = *fixture.tree;
    RecordingTreeDelegate& log = fixture.delegate;
    // The visible rows are ids 1 (Group A), 2, 3, 4 (Group B), 5, 6 and 7.

    fixture.Click(2u);
    fixture.Click(4u, MK_CONTROL);
    RequireTreeIds(fixture.Selected(), {3u, 5u}, "the multi-selection the group keys start from");
    Require(fixture.Key(VK_LEFT), "Left is handled on a row of a group");
    RequireTreeIds(fixture.Selected(), {4u}, "Left moves to the parent and selects it alone");
    Require(tree.GetFocusedItemId() == 4u, "the parent is the focused row");
    Require(fixture.Key(VK_RIGHT), "Right is handled on an expanded group");
    RequireTreeIds(fixture.Selected(), {5u}, "Right moves to the first row of the group and selects it alone");

    // Shift extends from the anchor to the parent, then to the first row of the group.
    fixture.Click(2u);
    Require(fixture.Key(VK_LEFT, MK_SHIFT), "Shift+Left is handled");
    RequireTreeIds(fixture.Selected(), {1u, 2u, 3u}, "Shift+Left extends the range from the anchor to the parent");
    Require(tree.GetFocusedItemId() == 1u, "the parent is the focused row at the end of the range");
    Require(fixture.Key(VK_RIGHT, MK_SHIFT), "Shift+Right is handled");
    RequireTreeIds(fixture.Selected(), {2u, 3u}, "Shift+Right extends the range from the anchor to the first row of the group");
    Require(tree.GetFocusedItemId() == 2u, "that row is the focused row");

    // Ctrl moves the focus alone.
    fixture.Click(2u);
    const size_t setChanges = log.selectionSetChangedCount;
    Require(fixture.Key(VK_LEFT, MK_CONTROL), "Ctrl+Left is handled");
    RequireTreeIds(fixture.Selected(), {3u}, "Ctrl+Left moves no selection");
    Require(tree.GetFocusedItemId() == 1u, "Ctrl+Left moved the focus to the parent");
    Require(fixture.Key(VK_RIGHT, MK_CONTROL), "Ctrl+Right is handled");
    RequireTreeIds(fixture.Selected(), {3u}, "Ctrl+Right moves no selection");
    Require(tree.GetFocusedItemId() == 2u, "Ctrl+Right moved the focus to the first row of the group");
    Require(log.selectionSetChangedCount == setChanges, "moving the focus alone does not change the set");

    // Left on an expanded group asks for its collapse and changes neither the selection nor the focus, with Shift too.
    Require(fixture.Key(VK_LEFT, MK_CONTROL), "Ctrl+Left returns to the group");
    const size_t togglesBefore = log.toggleCount;
    Require(fixture.Key(VK_LEFT, MK_SHIFT), "Shift+Left is handled on an expanded group");
    Require(log.toggleCount == togglesBefore + 1u && log.lastToggledItemId == 1u && ! log.lastExpandedState, "Left on an expanded group asks for its collapse");
    RequireTreeIds(fixture.Selected(), {3u}, "collapsing a group with Shift held extends nothing");
    Require(tree.GetFocusedItemId() == 1u && log.selectionSetChangedCount == setChanges, "collapsing moves neither the focus nor the selection");

    // Right on a collapsed group asks for its expansion, and leaves the selection alone too.
    TreeSelectionFixture collapsed({TreeItemData{.id = 1u, .text = L"Group", .depth = 0u, .hasChildren = true, .expanded = false},
                                    TreeItemData{.id = 2u, .text = L"Loose", .depth = 0u},
                                    TreeItemData{.id = 3u, .text = L"Other", .depth = 0u}});
    collapsed.Click(1u);
    collapsed.Click(2u, MK_CONTROL);
    RequireTreeIds(collapsed.Selected(), {2u, 3u}, "the selection next to a collapsed group");
    collapsed.tree->SetFocusedItemId(1u);
    const size_t collapsedSetChanges = collapsed.delegate.selectionSetChangedCount;
    Require(collapsed.Key(VK_RIGHT, MK_SHIFT), "Shift+Right is handled on a collapsed group");
    Require(collapsed.delegate.toggleCount == 1u && collapsed.delegate.lastToggledItemId == 1u && collapsed.delegate.lastExpandedState,
            "Right on a collapsed group asks for its expansion");
    RequireTreeIds(collapsed.Selected(), {2u, 3u}, "expanding a group with Shift held changes no selection");
    Require(collapsed.delegate.selectionSetChangedCount == collapsedSetChanges && collapsed.tree->GetFocusedItemId() == 1u,
            "expanding moves neither the focus nor the selection");
}

void TestTreeSelectionCallbacksFireOncePerChangeAndSeeTheFinishedSelection()
{
    using namespace DxUi;

    TreeSelectionFixture fixture(FlatTreeItems(6u));
    Tree& tree                 = *fixture.tree;
    RecordingTreeDelegate& log = fixture.delegate;
    const auto expectCalls     = [&](const char* order, const char* context)
    {
        Require(log.callOrder == order, context);
        log.callOrder.clear();
    };

    fixture.Click(1u);
    expectCalls("PS", "a click that changes the selection announces the row, then the set");
    RequireTreeIds(log.idsSeenByPrimaryCallback, {2u}, "the focused-item callback of a click already sees its selection");
    RequireTreeIds(log.idsSeenBySetCallback, {2u}, "the set callback sees the selection it reports");
    fixture.Click(1u);
    expectCalls("", "a click that leaves the set alone announces no selection membership change");
    fixture.Click(3u, MK_CONTROL);
    expectCalls("PS", "Ctrl+click that adds a row");
    RequireTreeIds(log.idsSeenBySetCallback, {2u, 4u}, "the set callback of Ctrl+click sees both rows");
    fixture.Click(3u, MK_CONTROL);
    expectCalls("PS", "Ctrl+click that removes a row");
    RequireTreeIds(log.lastSelectionSet, {2u}, "the set after the removal");
    Require(fixture.Key(VK_DOWN, MK_CONTROL), "Ctrl+Down is handled");
    expectCalls("", "moving focus alone does not announce a selection membership change");
    Require(fixture.Key('A', MK_CONTROL), "Ctrl+A is handled");
    expectCalls("PS", "Ctrl+A reports the unchanged primary and the new membership set; the focused row stays");
    Require(tree.OnSelectAll(fixture.host), "Ctrl+A again is handled");
    expectCalls("", "an unchanged set reports nothing");

    // The requests a UI Automation client makes notify like the gestures they stand for.
    Require(tree.RequestSelectVisibleItem(4u), "Select is handled");
    expectCalls("PS", "Select replaces the selection");
    RequireTreeIds(fixture.Selected(), {5u}, "Select");
    Require(tree.RequestAddVisibleItemToSelection(1u), "AddToSelection is handled");
    expectCalls("PS", "AddToSelection adds the row");
    Require(tree.RequestAddVisibleItemToSelection(1u), "AddToSelection of a selected row is handled");
    expectCalls("", "AddToSelection of a selected row changes no selection membership");
    RequireTreeIds(fixture.Selected(), {2u, 5u}, "AddToSelection is not a toggle");
    const std::optional<uint64_t> focusBeforeRemoval = tree.GetFocusedItemId();
    const size_t focusCallbacksBeforeRemoval         = log.focusChangedCount;
    Require(tree.RequestRemoveVisibleItemFromSelection(1u), "RemoveFromSelection is handled");
    expectCalls("PS", "removing the primary reports its replacement and the changed set without moving focus");
    RequireTreeIds(fixture.Selected(), {5u}, "RemoveFromSelection");
    Require(tree.GetSelectedItemId() == std::optional<uint64_t>(5u) && log.lastSelectedItemId == 5u,
            "removing the primary reports the remaining row as the new primary");
    Require(tree.GetFocusedItemId() == focusBeforeRemoval && log.focusChangedCount == focusCallbacksBeforeRemoval,
            "removing a selected row leaves the independent keyboard focus unchanged");
    Require(tree.RequestRemoveVisibleItemFromSelection(1u), "RemoveFromSelection of a row that is not selected is handled");
    expectCalls("", "removing a row that is not selected reports nothing");
    Require(! tree.RequestRemoveVisibleItemFromSelection(99u) && ! tree.RequestAddVisibleItemToSelection(99u), "a row that does not exist is refused");

    // The setters are silent: the application that calls them knows what it set.
    tree.SetSelectedItemId(3u);
    tree.SetSelectedItemIds(std::vector<uint64_t>{1u, 4u});
    tree.SetFocusedItemId(2u);
    tree.SetMultiSelectEnabled(false);
    tree.SetMultiSelectEnabled(true);
    expectCalls("", "no setter notifies");
}

void TestDisabledTreeRejectsPublicSelectionAndExpansionRequests()
{
    using namespace DxUi;

    TreeSelectionFixture fixture({TreeItemData{.id = 1u, .text = L"Group", .hasChildren = true, .expanded = false},
                                  TreeItemData{.id = 2u, .parentId = 1u, .text = L"Child", .depth = 1u}},
                                 true);
    fixture.tree->SetSelectedItemId(2u);
    fixture.tree->SetFocusedItemId(2u);
    fixture.tree->SetEnabled(false);
    const std::vector<uint64_t> selectionBefore = fixture.Selected();
    const std::optional<uint64_t> focusBefore   = fixture.tree->GetFocusedItemId();

    Require(! fixture.tree->RequestSelectVisibleItem(0u), "a disabled Tree refuses Select");
    Require(! fixture.tree->RequestAddVisibleItemToSelection(0u), "a disabled Tree refuses AddToSelection");
    Require(! fixture.tree->RequestRemoveVisibleItemFromSelection(1u), "a disabled Tree refuses RemoveFromSelection");
    Require(! fixture.tree->RequestExpandedState(0u, true), "a disabled Tree refuses Expand");

    TreeItemData group;
    fixture.model.GetVisibleItem(0u, group);
    Require(! group.expanded, "a disabled expansion request leaves its model row unchanged");
    Require(fixture.Selected() == selectionBefore && fixture.tree->GetFocusedItemId() == focusBefore, "disabled requests leave selection and focus unchanged");
    Require(fixture.delegate.callOrder.empty() && fixture.delegate.toggleCount == 0u, "disabled requests notify no selection or expansion callbacks");
}

void TestTreeSingleSelectionKeepsFocusSeparateAndSupportsOptionalRemoval()
{
    using namespace DxUi;

    struct FocusLog final : ITreeDelegate
    {
        void OnTreeFocusedItemChanged(Tree&, std::optional<uint64_t> itemId) override
        {
            focused.push_back(itemId);
        }
        void OnTreeSelectionSetChanged(std::span<const uint64_t> ids) override
        {
            selectionSets.emplace_back(ids.begin(), ids.end());
        }
        std::vector<std::optional<uint64_t>> focused;
        std::vector<std::vector<uint64_t>> selectionSets;
    } focusLog;

    TreeSelectionFixture fixture(FlatTreeItems(4u), false);
    Tree& tree = *fixture.tree;
    tree.SetDelegate(&focusLog);
    tree.SetSelectedItemId(2u);
    tree.SetFocusedItemId(4u);
    Require(tree.GetSelectedItemId() == 2u && tree.GetFocusedItemId() == 4u, "a silent focus move does not replace the single selected item");
    Require(focusLog.focused.empty(), "the silent focus setter does not notify");
    Require(tree.RequestFocusVisibleItem(1u), "UI Automation focus-only request accepts a visible row");
    Require(tree.GetSelectedItemId() == 2u && tree.GetFocusedItemId() == 2u, "focus-only request updates focus while retaining the single selection");
    Require(focusLog.focused == std::vector<std::optional<uint64_t>>{2u}, "focus request notifies the independent focus callback");
    Require(focusLog.selectionSets.empty(), "focus-only UI Automation request does not report membership changes");

    Require(tree.RequestAddVisibleItemToSelection(1u), "AddToSelection of the selected single row is handled");
    Require(tree.GetSelectedItemId() == 2u && focusLog.selectionSets.empty(), "single-select Add of the current item is idempotent");
    Require(! tree.RequestAddVisibleItemToSelection(0u), "single-select Add refuses a different row while selection is occupied");
    Require(tree.RequestRemoveVisibleItemFromSelection(1u), "RemoveFromSelection can clear the optional single selection");
    Require(! tree.GetSelectedItemId().has_value() && tree.GetFocusedItemId() == 2u, "removing the selected row keeps focus and leaves no selected value");
    Require(! focusLog.selectionSets.empty() && focusLog.selectionSets.back().empty(), "clearing single selection reports an empty membership set");
    Require(tree.RequestAddVisibleItemToSelection(0u), "AddToSelection can fill an empty single selection");
    Require(tree.GetSelectedItemId() == 1u && tree.GetFocusedItemId() == 1u, "single-select Add establishes both membership and focus");
}

void TestTreeRightToLeftMirrorsTheExpanderHitTarget()
{
    using namespace DxUi;

    TreeSelectionFixture fixture({TreeItemData{.id = 1u, .text = L"Group", .hasChildren = true, .expanded = true},
                                  TreeItemData{.id = 2u, .parentId = 1u, .text = L"Child", .depth = 1u}},
                                 false);
    Tree& tree = *fixture.tree;
    tree.SetFlowDirection(FlowDirection::RightToLeft);
    const D2D1_RECT_F row                = tree.GetVisibleItemHitRect(0u).value();
    const D2D1_POINT_2F mirroredExpander = D2D1::Point2F(row.right - 10.0f, (row.top + row.bottom) * 0.5f);
    Require(tree.OnMouseDown(fixture.host, mirroredExpander, false, 0u), "the mirrored RTL expander accepts pointer input");
    static_cast<void>(tree.OnMouseUp(fixture.host, mirroredExpander, false, 0u));
    Require(fixture.delegate.toggleCount == 1u && fixture.delegate.lastToggledItemId == 1u && ! fixture.delegate.lastExpandedState,
            "the RTL-side expander hit toggles the group row");
    auto appearance                 = tree.GetAppearance();
    appearance.reserveExpanderSpace = true;
    tree.SetAppearance(appearance);
    const auto metrics               = tree.GetItemLayoutMetrics(fixture.host, 0u);
    const D2D1_POINT_2F reservedEdge = D2D1::Point2F(metrics.expanderRect.left + 1.0f, (metrics.expanderRect.top + metrics.expanderRect.bottom) * 0.5f);
    Require(tree.OnMouseDown(fixture.host, reservedEdge, false, 0u), "the mirrored reserved expander lane accepts its whole width");
    static_cast<void>(tree.OnMouseUp(fixture.host, reservedEdge, false, 0u));
    Require(fixture.delegate.toggleCount == 2u, "the reserved RTL expander hit toggles the same group");
}

void TestTreeIdempotentAddPreservesFocusAndSelectAllKeepsItsPrimary()
{
    using namespace DxUi;

    struct SelectionLog final : ITreeDelegate
    {
        void OnTreeSelectionChanged(uint64_t itemId) override
        {
            primaryChanges.push_back(itemId);
        }
        void OnTreeSelectionSetChanged(std::span<const uint64_t> ids) override
        {
            selectionSets.emplace_back(ids.begin(), ids.end());
        }
        void OnTreeFocusedItemChanged(Tree&, std::optional<uint64_t> itemId) override
        {
            focusChanges.push_back(itemId);
        }
        std::vector<uint64_t> primaryChanges;
        std::vector<std::vector<uint64_t>> selectionSets;
        std::vector<std::optional<uint64_t>> focusChanges;
    } log;

    TreeSelectionFixture fixture(FlatTreeItems(5u));
    Tree& tree = *fixture.tree;
    tree.SetDelegate(&log);
    const std::array<uint64_t, 2> initialSelection{2u, 4u};
    tree.SetSelectedItemIds(initialSelection);
    tree.SetFocusedItemId(3u);

    Require(tree.RequestAddVisibleItemToSelection(1u), "adding an already-selected row is handled");
    RequireTreeIds(tree.GetSelectedItemIds(), {2u, 4u}, "an idempotent Add keeps membership unchanged");
    Require(tree.GetSelectedItemId() == 4u && tree.GetFocusedItemId() == 3u, "an idempotent Add leaves primary and focus unchanged");
    Require(log.primaryChanges.empty() && log.selectionSets.empty() && log.focusChanges.empty(), "an idempotent Add sends no callbacks");
    Require(fixture.Key(VK_DOWN, MK_SHIFT), "Shift+Down after Add is handled");
    RequireTreeIds(tree.GetSelectedItemIds(), {4u}, "an idempotent Add preserves the anchor at the existing primary");
    log.primaryChanges.clear();
    log.selectionSets.clear();
    log.focusChanges.clear();
    tree.SetSelectedItemIds(initialSelection);
    tree.SetFocusedItemId(3u);

    Require(tree.OnSelectAll(fixture.host), "Select All handles the current visible rows");
    RequireTreeIds(tree.GetSelectedItemIds(), {1u, 2u, 3u, 4u, 5u}, "Select All extends membership to every visible item");
    Require(tree.GetSelectedItemId() == 4u && tree.GetFocusedItemId() == 3u, "Select All preserves the selected primary and separate focus");
    Require(log.primaryChanges == std::vector<uint64_t>{4u}, "the selection callback names the selected primary, not the final range member");
    Require(log.selectionSets.size() == 1u && log.focusChanges.empty(), "Select All reports membership once and leaves focus callbacks alone");

    Require(tree.RequestRemoveVisibleItemFromSelection(3u), "removing the selected primary is handled");
    Require(tree.GetSelectedItemId() == 5u && tree.IsItemSelected(5u), "removing the primary chooses the last remaining selected member");
    Require(log.primaryChanges == std::vector<uint64_t>({4u, 5u}), "the membership callback follows the reconciled primary");

    tree.SetSelectedItemId(std::nullopt);
    tree.SetFocusedItemId(3u);
    log.primaryChanges.clear();
    log.selectionSets.clear();
    log.focusChanges.clear();
    Require(tree.OnSelectAll(fixture.host), "Select All also handles a previously empty selection");
    Require(tree.GetSelectedItemId() == 3u && tree.GetFocusedItemId() == 3u, "Select All uses an existing focused row as primary when there was none");
    Require(log.primaryChanges == std::vector<uint64_t>{3u}, "the empty-selection Select All callback reports its focused primary");

    tree.SetSelectedItemId(std::nullopt);
    tree.SetFocusedItemId(std::nullopt);
    log.primaryChanges.clear();
    log.selectionSets.clear();
    Require(tree.OnSelectAll(fixture.host), "Select All handles the absence of both selection and focus");
    Require(tree.GetSelectedItemId() == 5u && tree.GetFocusedItemId() == 1u,
            "Select All falls back to the final visible item as primary and the first as focus");
    Require(log.primaryChanges == std::vector<uint64_t>{5u}, "the no-focus Select All callback reports its final visible primary");
}

void TestTreeSelectAllStopsWhenSelectionCallbackReplacesItsDelegate()
{
    using namespace DxUi;

    struct CallbackCounts
    {
        size_t primary = 0u;
        size_t sets    = 0u;
        size_t focus   = 0u;
    };
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: repository maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4626 5027)
    struct ReplacementDelegate final : ITreeDelegate
    {
        explicit ReplacementDelegate(CallbackCounts& counts) noexcept : counts(counts)
        {
        }
        void OnTreeSelectionChanged(uint64_t) override
        {
            ++counts.primary;
        }
        void OnTreeSelectionSetChanged(std::span<const uint64_t>) override
        {
            ++counts.sets;
        }
        void OnTreeFocusedItemChanged(Tree&, std::optional<uint64_t>) override
        {
            ++counts.focus;
        }
        CallbackCounts& counts;
    };
#pragma warning(pop)
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: repository maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4626 5027)
    struct RetiringDelegate final : ITreeDelegate
    {
        RetiringDelegate(Tree& tree, std::unique_ptr<RetiringDelegate>& owner, ITreeDelegate* replacement, CallbackCounts& counts) noexcept
            : tree(tree),
              owner(owner),
              replacement(replacement),
              counts(counts)
        {
        }
        void OnTreeSelectionChanged(uint64_t) override
        {
            ++counts.primary;
            tree.SetDelegate(replacement);
            owner.reset();
        }
        void OnTreeSelectionSetChanged(std::span<const uint64_t>) override
        {
            ++counts.sets;
        }
        void OnTreeFocusedItemChanged(Tree&, std::optional<uint64_t>) override
        {
            ++counts.focus;
        }
        Tree& tree;
        std::unique_ptr<RetiringDelegate>& owner;
        ITreeDelegate* replacement;
        CallbackCounts& counts;
    };
#pragma warning(pop)

    for (const bool replaceDelegate : {false, true})
    {
        TreeSelectionFixture fixture(FlatTreeItems(5u));
        Tree& tree = *fixture.tree;
        CallbackCounts counts{};
        ReplacementDelegate replacement(counts);
        std::unique_ptr<RetiringDelegate> retiring;
        retiring = std::make_unique<RetiringDelegate>(tree, retiring, replaceDelegate ? &replacement : nullptr, counts);
        tree.SetDelegate(retiring.get());
        const std::array<uint64_t, 1u> initialSelection{2u};
        tree.SetSelectedItemIds(initialSelection);
        tree.SetFocusedItemId(std::nullopt);

        Require(tree.OnSelectAll(fixture.host), "Select All remains handled when its delegate changes during notification");
        Require(! retiring, "the selection callback retires the previous borrowed delegate");
        Require(counts.primary == 1u && counts.sets == 0u && counts.focus == 0u,
                "a replaced delegate receives no later callbacks from the same selection-and-focus operation");
        RequireTreeIds(tree.GetSelectedItemIds(), {1u, 2u, 3u, 4u, 5u}, "Select All commits complete selection before the delegate is replaced");
    }
}

void TestTreeSelectionSetCallbackMayDestroyTheTree()
{
    using namespace DxUi;

    class RootReplacingDelegate final : public ITreeDelegate
    {
    public:
        explicit RootReplacingDelegate(WindowHost& host) noexcept : _host(host)
        {
        }

        RootReplacingDelegate(const RootReplacingDelegate&)            = delete;
        RootReplacingDelegate(RootReplacingDelegate&&)                 = delete;
        RootReplacingDelegate& operator=(const RootReplacingDelegate&) = delete;
        RootReplacingDelegate& operator=(RootReplacingDelegate&&)      = delete;

        void OnTreeSelectionSetChanged(std::span<const uint64_t> selectedItemIds) override
        {
            ++setChanges;
            selected.assign(selectedItemIds.begin(), selectedItemIds.end());
            _host.SetRoot(std::make_unique<Panel>());
        }

        size_t setChanges = 0u;
        std::vector<uint64_t> selected;

    private:
        WindowHost& _host;
    };

    // Every gesture that reaches the set callback: each leaves nothing of the destroyed tree to touch afterwards.
    for (int gesture = 0; gesture < 5; ++gesture)
    {
        WindowHost host;
        EnableMotionForTest(host);
        auto root  = std::make_unique<Panel>();
        auto* tree = root->AddChild<Tree>();
        tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 260.0f));
        MutableTreeModel model;
        model.SetVisibleItems(FlatTreeItems(5u));
        RootReplacingDelegate delegate(host);
        tree->SetModel(&model);
        tree->SetDelegate(&delegate);
        tree->SetMultiSelectEnabled(true);
        host.SetRoot(std::move(root));
        static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 280.0f));
        const auto rowPoint = [&](size_t index)
        {
            const std::optional<D2D1_RECT_F> rect = tree->GetVisibleItemHitRect(index);
            Require(rect.has_value(), "the row has a hit rectangle");
            return D2D1::Point2F((rect->left + rect->right) * 0.5f, (rect->top + rect->bottom) * 0.5f);
        };
        switch (gesture)
        {
            case 0: Require(tree->OnMouseDown(host, rowPoint(1u), false, 0u), "a click is handled"); break;
            case 1: Require(tree->OnMouseDown(host, rowPoint(1u), false, MK_CONTROL), "a Ctrl+click is handled"); break;
            case 2: Require(tree->OnKeyDown(host, VK_SPACE, MK_CONTROL), "Ctrl+Space is handled"); break;
            case 3: Require(tree->OnSelectAll(host), "Ctrl+A is handled"); break;
            default: static_cast<void>(tree->RequestSelectVisibleItem(2u)); break; // False once the delegate destroyed the tree.
        }
        Require(delegate.setChanges == 1u && ! delegate.selected.empty(), "the set callback ran once for the gesture");
        Require(host.GetRoot() != nullptr, "the callback replaced the root without the tree touching itself afterwards");
    }

    // A release that collapses a multi-selection reaches the callback too.
    WindowHost host;
    EnableMotionForTest(host);
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 260.0f));
    MutableTreeModel model;
    model.SetVisibleItems(FlatTreeItems(5u));
    RootReplacingDelegate delegate(host);
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);
    tree->SetMultiSelectEnabled(true);
    tree->SetReorderEnabled(true);
    tree->SetSelectedItemIds(std::vector<uint64_t>{2u, 3u});
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 280.0f));
    const std::optional<D2D1_RECT_F> rect = tree->GetVisibleItemHitRect(2u);
    Require(rect.has_value(), "the third row has a hit rectangle");
    const D2D1_POINT_2F point = D2D1::Point2F((rect->left + rect->right) * 0.5f, (rect->top + rect->bottom) * 0.5f);
    Require(tree->OnMouseDown(host, point, false, 0u), "a press on a selected row is handled");
    Require(delegate.setChanges == 0u, "the press leaves the selection for the release");
    static_cast<void>(tree->OnMouseUp(host, point, false, 0u));
    Require(delegate.setChanges == 1u && host.GetRoot() != nullptr, "the collapsing release reached the callback, and the tree did not touch itself after it");
}

void TestTreeMultiSelectionSurvivesModelChangesExpandCollapseAndScrolling()
{
    using namespace DxUi;

    const TreeItemData group{.id = 1u, .text = L"Group", .depth = 0u, .hasChildren = true, .expanded = true};
    const TreeItemData collapsedGroup{.id = 1u, .text = L"Group", .depth = 0u, .hasChildren = true, .expanded = false};
    const auto row      = [](uint64_t id, uint32_t depth = 0u) { return TreeItemData{.id = id, .text = L"Row " + std::to_wstring(id), .depth = depth}; };
    const auto expanded = [&]() { return std::vector<TreeItemData>{group, row(2u, 1u), row(3u, 1u), row(4u), row(5u), row(6u), row(7u), row(8u)}; };

    TreeSelectionFixture fixture(expanded());
    Tree& tree                 = *fixture.tree;
    RecordingTreeDelegate& log = fixture.delegate;
    fixture.Click(1u);
    fixture.Click(2u, MK_CONTROL);
    fixture.Click(4u, MK_CONTROL);
    fixture.Click(6u, MK_CONTROL);
    RequireTreeIds(fixture.Selected(), {2u, 3u, 5u, 7u}, "the selection the model changes start from");
    const size_t setChanges = log.selectionSetChangedCount;

    // Collapsing the group hides two selected rows: they leave the selection, the others stay, nothing else is reported.
    fixture.model.SetVisibleItems({collapsedGroup, row(4u), row(5u), row(6u), row(7u), row(8u)});
    tree.NotifyDataChanged();
    RequireTreeIds(fixture.Selected(), {5u, 7u}, "collapsing drops the rows it hides");
    Require(log.selectionSetChangedCount == setChanges + 1u, "the delegate hears of the dropped rows once");
    RequireTreeIds(log.lastSelectionSet, {5u, 7u}, "the set callback of a collapse");
    Require(tree.GetFocusedItemId() == 7u, "the focused row survived");

    // Expanding shows them again, unselected.
    fixture.model.SetVisibleItems(expanded());
    tree.NotifyDataChanged();
    RequireTreeIds(fixture.Selected(), {5u, 7u}, "expanding selects nothing");
    Require(log.selectionSetChangedCount == setChanges + 1u, "an unchanged selection is not reported");

    // Rows that move keep their selection and the order follows the model; moving is not a change of selection.
    fixture.model.SetVisibleItems({row(7u), group, row(2u, 1u), row(3u, 1u), row(4u), row(5u), row(6u), row(8u)});
    tree.NotifyDataChanged();
    RequireTreeIds(fixture.Selected(), {7u, 5u}, "the selection follows the model's order");
    Require(log.selectionSetChangedCount == setChanges + 1u, "rows that only moved change no selection");

    // A removed row leaves it, and so does the focused row.
    fixture.model.SetVisibleItems({row(7u), group, row(2u, 1u), row(3u, 1u), row(4u), row(6u), row(8u)});
    tree.NotifyDataChanged();
    RequireTreeIds(fixture.Selected(), {7u}, "a removed row leaves the selection");
    Require(log.selectionSetChangedCount == setChanges + 2u, "the removal was reported once");
    const size_t focusChanges = log.focusChangedCount;
    fixture.model.SetVisibleItems({group, row(2u, 1u), row(3u, 1u), row(4u), row(6u), row(8u)});
    tree.NotifyDataChanged();
    Require(fixture.Selected().empty() && ! tree.GetSelectedItemId().has_value(), "the last selected row left");
    Require(log.selectionSetChangedCount == setChanges + 3u && log.lastSelectionSet.empty(), "an empty selection is reported");
    Require(log.focusChangedCount == focusChanges + 1u && ! log.lastFocusedItemId.has_value(), "removing the focused row reports focus becoming empty");
    Require(! tree.GetFocusedItemId().has_value() && ! tree.GetSelectedItemId().has_value(),
            "removing the final selected row leaves focus and membership empty");

    // Another model keeps the ids it also shows.
    tree.SetSelectedItemIds(std::vector<uint64_t>{2u, 4u, 8u});
    RequireTreeIds(fixture.Selected(), {2u, 4u, 8u}, "the selection set for the model swap");
    const size_t beforeSwap = log.selectionSetChangedCount;
    MutableTreeModel other;
    other.SetVisibleItems({row(8u), row(4u), row(100u)});
    tree.SetModel(&other);
    RequireTreeIds(fixture.Selected(), {8u, 4u}, "a new model keeps the selected ids it shows, in its order");
    Require(log.selectionSetChangedCount == beforeSwap + 1u, "the model swap reported its dropped row once");
    tree.SetModel(nullptr);
    Require(fixture.Selected().empty() && log.selectionSetChangedCount == beforeSwap + 2u, "a tree without a model selects nothing");
    tree.SetModel(&fixture.model);

    // Scrolling changes no selection, and a click after it toggles the row that is under the pointer.
    TreeSelectionFixture tall(FlatTreeItems(40u), true, false, 140.0f);
    tall.Click(1u);
    tall.Click(3u, MK_CONTROL);
    Require(tall.tree->OnMouseWheel(tall.host, D2D1::Point2F(40.0f, 40.0f), -static_cast<float>(WHEEL_DELTA) * 2.0f, 0u), "the wheel scrolls");
    SettleScrollMotionForTest(tall.host, *tall.tree);
    Require(tall.tree->GetFirstVisibleItemIndex() > 0u, "the tree scrolled");
    RequireTreeIds(tall.Selected(), {2u, 4u}, "scrolling keeps the selection");
    const size_t first = tall.tree->GetFirstVisibleItemIndex();
    Require(tall.tree->OnMouseDown(tall.host, D2D1::Point2F(40.0f, 16.0f), false, MK_CONTROL), "a Ctrl+click after scrolling is handled");
    RequireTreeIds(tall.Selected(), {2u, 4u, static_cast<uint64_t>(first + 1u)}, "a click after scrolling toggles the row under the pointer");
    Require(tall.Key(VK_END, MK_CONTROL), "Ctrl+End is handled");
    Require(tall.tree->GetFocusedItemId() == 40u && tall.Selected().size() == 3u, "Ctrl+End scrolls to the last row and keeps the selection");
    Require(tall.tree->GetFirstVisibleItemIndex() > first, "moving the focus scrolls it into view");
}

void TestTreeGrowingViewportClampsScrollAndSelectionSettersInvalidate()
{
    using namespace DxUi;
    TreeSelectionFixture fixture(FlatTreeItems(12u), true, false, 120.f);
    auto& tree = *fixture.tree;
    Require(tree.OnMouseWheel(fixture.host, D2D1::Point2F(40.f, 40.f), -1200.f, 0u), "small tree viewport actually scrolls");
    SettleScrollMotionForTest(fixture.host, tree);
    Require(tree.DebugGetVerticalScrollDip() > 0.f && tree.GetFirstVisibleItemIndex() > 0u, "the tree starts beyond its first authored row");
    tree.SetBounds(D2D1::RectF(0.f, 0.f, 240.f, 600.f));
    Require(tree.DebugGetVerticalScrollDip() == 0.f && tree.GetFirstVisibleItemIndex() == 0u,
            "growing the tree to fit its rows clamps its retained scroll offset immediately");
    auto before = fixture.host.DebugGetInvalidateCount();
    tree.SetSelectedItemId(2u);
    Require(fixture.host.DebugGetInvalidateCount() > before, "single-id tree selection explicitly invalidates its attached host");
    before = fixture.host.DebugGetInvalidateCount();
    tree.SetSelectedItemIds(std::vector<std::uint64_t>{1u, 3u});
    Require(fixture.host.DebugGetInvalidateCount() > before, "multi-id tree selection explicitly invalidates its attached host");
    RequireTreeIds(fixture.Selected(), {1u, 3u}, "tree repaint assertions retain independently expected selected ids");
}
void TestTreeMultiSelectPaintsEverySelectedRowWithTheSelectionColors()
{
    using namespace DxUi;

    const ThemePalette theme = MakeAnimatedTestThemePalette(false);
    TreeSelectionFixture fixture(FlatTreeItems(5u));
    Tree& tree = *fixture.tree;
    fixture.host.SetTheme(theme);
    tree.SetSelectedItemIds(std::vector<uint64_t>{1u, 3u, 4u});
    fixture.host.SetFocusControl(&tree);
    TreeDebugRowVisualState state{};

    // Every selected row takes the selection colors, as Grid rows do; only the focused row shows the focus ring.
    for (const size_t index : {0u, 2u, 3u})
    {
        Require(tree.DebugGetRowVisualState(theme, index, true, state) && state.selected, "a selected row reports itself selected");
        Require(state.fillArgb == PackColorForTest(theme.selectionFill), "a selected row of a focused tree is filled with the selection color");
        Require(state.textArgb == PackColorForTest(theme.selectionText), "a selected row of a focused tree uses the selection text color");
        Require(state.current == (index == 3u) && state.showFocus == (index == 3u), "only the focused row owns the focus ring");
    }
    for (const size_t index : {1u, 4u})
    {
        Require(tree.DebugGetRowVisualState(theme, index, true, state) && ! state.selected && ! state.current && ! state.showFocus,
                "a row outside the selection is plain");
        Require(state.fillArgb == 0u && state.textArgb == PackColorForTest(theme.text), "a row outside the selection keeps the row colors");
    }

    // A focused row outside the selection owns the ring, and the selected row it left has none.
    tree.SetFocusedItemId(2u);
    Require(tree.DebugGetRowVisualState(theme, 1u, true, state) && ! state.selected && state.current && state.showFocus,
            "the focused row shows the ring without being selected");
    Require(tree.DebugGetRowVisualState(theme, 3u, true, state) && state.selected && ! state.showFocus, "a selected row that is not focused has no ring");
    Require(tree.DebugGetRowVisualState(theme, 1u, false, state) && ! state.showFocus, "the ring follows keyboard-focus visibility");

    // An unfocused tree shows the selection with the inactive fill and normal text, on every selected row.
    fixture.host.SetFocusControl(nullptr);
    for (const size_t index : {0u, 2u, 3u})
    {
        Require(tree.DebugGetRowVisualState(theme, index, true, state) && state.selected, "a selected row of an unfocused tree reports itself selected");
        Require(state.fillArgb == PackColorForTest(theme.selectionInactiveFill),
                "a selected row of an unfocused tree is filled with the inactive selection color");
        Require(state.textArgb == PackColorForTest(ResolveInactiveSelectionTextColor(theme, theme.text, theme.surfaceBackground)),
                "a selected row of an unfocused tree uses text contrasting with its painted inactive fill");
    }

    for (const bool dark : {false, true})
    {
        const ThemePalette polarityTheme = MakeDefaultThemePalette(dark);
        Require(tree.DebugGetRowVisualState(polarityTheme, 0u, true, state), "unfocused Tree resolves selected text in both light and dark themes");
        const D2D1_COLOR_F paintedFill = CompositeOverBackground(polarityTheme.selectionInactiveFill, polarityTheme.surfaceBackground);
        Require(state.textArgb == PackColorForTest(ResolveInactiveSelectionTextColor(polarityTheme, polarityTheme.text, polarityTheme.surfaceBackground)),
                "unfocused Tree preserves readable text or substitutes contrast over the painted alpha selection");
    }

    auto distinctTextTheme                  = MakeDefaultThemePalette(false);
    distinctTextTheme.surfaceBackground     = D2D1::ColorF(D2D1::ColorF::White);
    distinctTextTheme.selectionInactiveFill = D2D1::ColorF(D2D1::ColorF::White);
    distinctTextTheme.text                  = D2D1::ColorF(D2D1::ColorF::Black);
    distinctTextTheme.selectionText         = D2D1::ColorF(0x000099);
    Require(tree.DebugGetRowVisualState(distinctTextTheme, 0u, true, state) && state.textArgb == 0xff000000u,
            "an unfocused selection prefers normal black text even when blue selection text also has sufficient contrast");

    const auto checkHighContrastPair = [&](uint32_t backgroundArgb, uint32_t textArgb, uint32_t selectionArgb, uint32_t selectionTextArgb, bool darkBase)
    {
        ThemeColors colors{.sizeBytes = sizeof(ThemeColors)};
        colors.backgroundArgb          = backgroundArgb;
        colors.textArgb                = textArgb;
        colors.selectionBackgroundArgb = selectionArgb;
        colors.selectionTextArgb       = selectionTextArgb;
        colors.accentArgb              = 0xFF0078D4u;
        colors.darkMode                = darkBase ? TRUE : FALSE;
        colors.darkBase                = darkBase ? TRUE : FALSE;
        colors.highContrast            = TRUE;
        const ThemePalette palette     = MakeThemePalette(colors);
        Require(tree.DebugGetRowVisualState(palette, 0u, true, state), "unfocused Tree resolves a selected row in high contrast");
        Require(state.textArgb == PackColorForTest(palette.selectionText), "unfocused high-contrast Tree preserves the explicit HighlightText pair");
    };
    checkHighContrastPair(0xFF202020u, 0xFFFFFFFFu, 0xFF8EE3F0u, 0xFF263B50u, true);  // Aquatic-like.
    checkHighContrastPair(0xFFFFFAEFu, 0xFF3D3D3Du, 0xFF903909u, 0xFFFFF5E3u, false); // Desert-like.

    // The same rows reach the screen: sample the rendered rows of a window.
    AttachedHostWindow window;
    window.Host().SetTheme(theme);
    auto root  = std::make_unique<Panel>();
    auto* live = root->AddChild<Tree>();
    live->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 150.0f));
    MutableTreeModel model;
    model.SetVisibleItems(FlatTreeItems(5u));
    live->SetModel(&model);
    live->SetMultiSelectEnabled(true);
    live->SetSelectedItemIds(std::vector<uint64_t>{1u, 3u, 4u});
    window.Host().SetRoot(std::move(root));
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.Host().SetFocusControl(live);
    window.PumpMessages();
    WindowHostBitmapCapture capture;
    Require(window.Host().DebugCaptureBitmap(capture), "capture the multi-select tree");
    const auto pixelAt = [&](size_t visibleIndex)
    {
        const std::optional<D2D1_RECT_F> rect = live->GetVisibleItemHitRect(visibleIndex);
        Require(rect.has_value(), "the painted row has a hit rectangle");
        // Near the right end of the row: no text, icon or badge there, only the row's fill.
        const float xPx = window.Host().DipsToPixels(rect->right - 24.0f);
        const float yPx = window.Host().DipsToPixels((rect->top + rect->bottom) * 0.5f);
        const size_t x  = static_cast<size_t>(xPx);
        const size_t y  = static_cast<size_t>(yPx);
        Require(x < capture.widthPx && y < capture.heightPx, "the sampled pixel lies in the capture");
        const uint8_t* bgra = capture.bgraPixels.data() + (((y * capture.widthPx) + x) * 4u);
        return D2D1::ColorF(static_cast<float>(bgra[2]) / 255.0f, static_cast<float>(bgra[1]) / 255.0f, static_cast<float>(bgra[0]) / 255.0f);
    };
    const auto nearSelectionFill = [&](const D2D1_COLOR_F& color)
    {
        return std::abs(color.r - theme.selectionFill.r) < 0.02f && std::abs(color.g - theme.selectionFill.g) < 0.02f &&
               std::abs(color.b - theme.selectionFill.b) < 0.02f;
    };
    for (const size_t index : {0u, 2u, 3u})
    {
        Require(nearSelectionFill(pixelAt(index)), "every selected row is painted with the selection color");
    }
    for (const size_t index : {1u, 4u})
    {
        Require(! nearSelectionFill(pixelAt(index)), "a row outside the selection is not painted with the selection color");
    }
}

void TestTreeDragReorderKeepsItsSourceAndTheMultiSelection()
{
    using namespace DxUi;

    TreeSelectionFixture fixture(FlatTreeItems(5u, 10u), true, true);
    Tree& tree                 = *fixture.tree;
    RecordingTreeDelegate& log = fixture.delegate;
    // The rows are ids 10, 11, 12, 13 and 14 from the top.
    fixture.Click(1u);
    fixture.Click(3u, MK_CONTROL);
    RequireTreeIds(fixture.Selected(), {11u, 13u}, "the multi-selection the drags start from");

    // A press with Ctrl or Shift is a selection gesture, never a drag, however far the pointer goes.
    Require(tree.OnMouseDown(fixture.host, fixture.RowPoint(4u), false, MK_CONTROL), "a Ctrl+press is handled");
    Require(tree.OnMouseMove(fixture.host, fixture.RowPoint(0u, 0.2f), MK_CONTROL), "the pointer moves after a Ctrl+press");
    static_cast<void>(tree.OnMouseUp(fixture.host, fixture.RowPoint(0u, 0.2f), false, MK_CONTROL));
    Require(log.reorderCount == 0u && fixture.host.GetCapturedControl() == nullptr, "Ctrl+press does not start a row drag");
    RequireTreeIds(fixture.Selected(), {11u, 13u, 14u}, "the Ctrl+press toggled its row");
    Require(tree.OnMouseDown(fixture.host, fixture.RowPoint(4u), false, MK_SHIFT), "a Shift+press is handled");
    Require(tree.OnMouseMove(fixture.host, fixture.RowPoint(0u, 0.2f), MK_SHIFT), "the pointer moves after a Shift+press");
    static_cast<void>(tree.OnMouseUp(fixture.host, fixture.RowPoint(0u, 0.2f), false, MK_SHIFT));
    Require(log.reorderCount == 0u, "Shift+press does not start a row drag");
    fixture.Click(1u);
    fixture.Click(3u, MK_CONTROL);
    RequireTreeIds(fixture.Selected(), {11u, 13u}, "the multi-selection again");

    // A drag of a selected row keeps the whole selection, and the drop names the dragged row alone.
    const size_t setChangesBeforeDrag = log.selectionSetChangedCount;
    fixture.Press(3u);
    RequireTreeIds(fixture.Selected(), {11u, 13u}, "a press on a selected row keeps the multi-selection while the pointer is down");
    Require(log.selectionSetChangedCount == setChangesBeforeDrag, "the press reports no change of selection");
    Require(tree.GetFocusedItemId() == 13u, "the press focuses the row it landed on");
    Require(tree.OnMouseMove(fixture.host, fixture.RowPoint(0u, 0.2f), 0u), "the drag follows the pointer");
    static_cast<void>(tree.OnMouseUp(fixture.host, fixture.RowPoint(0u, 0.2f), false, 0u));
    Require(log.reorderCount == 1u, "the release commits one reorder");
    Require(log.lastDrop.sourceId == 13u && log.lastDrop.targetId == 10u && log.lastDrop.place == TreeDropPlace::Before,
            "the drop names the dragged row alone");
    RequireTreeIds(log.idsSeenByReorderCallback, {11u, 13u}, "the delegate can apply the drop to the selection that still holds the source");
    RequireTreeIds(fixture.Selected(), {11u, 13u}, "the drag left the selection as it was");
    Require(log.selectionSetChangedCount == setChangesBeforeDrag, "the drag reported no change of selection");

    // A click on a selected row of a multi-selection selects that row alone once the pointer is up.
    log.callOrder.clear();
    fixture.Press(3u);
    Require(log.callOrder.empty(), "pressing a selected row reports no membership change before release");
    fixture.Release(3u);
    RequireTreeIds(fixture.Selected(), {13u}, "the release of a click collapses the selection to the row");
    Require(log.callOrder == "PS", "the release reports the set once and does not announce the row twice");
    Require(log.reorderCount == 1u, "a click is not a reorder");

    // Escape and capture loss cancel the drag and its collapse: the selection stays as it was.
    fixture.Click(1u, MK_CONTROL);
    RequireTreeIds(fixture.Selected(), {11u, 13u}, "the multi-selection before Escape");
    fixture.Press(1u);
    Require(tree.OnMouseMove(fixture.host, fixture.RowPoint(4u, 0.8f), 0u), "the drag moves before Escape");
    Require(tree.OnKeyDown(fixture.host, VK_ESCAPE, 0u), "Escape cancels the drag");
    static_cast<void>(tree.OnMouseUp(fixture.host, fixture.RowPoint(4u, 0.8f), false, 0u));
    Require(log.reorderCount == 1u, "Escape reports no reorder");
    RequireTreeIds(fixture.Selected(), {11u, 13u}, "Escape leaves the multi-selection alone");
    fixture.Press(1u);
    tree.OnCaptureLost(fixture.host);
    static_cast<void>(tree.OnMouseUp(fixture.host, fixture.RowPoint(1u), false, 0u));
    RequireTreeIds(fixture.Selected(), {11u, 13u}, "capture loss leaves the multi-selection alone");
    Require(log.reorderCount == 1u, "capture loss reports no reorder");

    // A press on a row outside the selection selects it alone first, and that row is the source.
    fixture.Press(2u);
    RequireTreeIds(fixture.Selected(), {12u}, "a press outside the selection selects its row alone");
    Require(tree.OnMouseMove(fixture.host, fixture.RowPoint(4u, 0.8f), 0u), "the drag moves");
    static_cast<void>(tree.OnMouseUp(fixture.host, fixture.RowPoint(4u, 0.8f), false, 0u));
    Require(log.reorderCount == 2u && log.lastDrop.sourceId == 12u && log.lastDrop.targetId == 14u && log.lastDrop.place == TreeDropPlace::After,
            "the row that was pressed is the dragged row");
    RequireTreeIds(log.idsSeenByReorderCallback, {12u}, "the selection at that drop is the dragged row alone");

    // Without reordering a press on a selected row collapses the selection at once, as Grid does.
    TreeSelectionFixture still(FlatTreeItems(5u, 10u));
    still.Click(1u);
    still.Click(3u, MK_CONTROL);
    still.Press(3u);
    RequireTreeIds(still.Selected(), {13u}, "a tree that cannot reorder collapses the selection on press");
}

void TestTreeMultiSelectContextMenuExpanderAndDoubleClickKeepTheSelectionRules()
{
    using namespace DxUi;

    TreeSelectionFixture fixture(GroupedTreeItems());
    Tree& tree                 = *fixture.tree;
    RecordingTreeDelegate& log = fixture.delegate;
    fixture.Click(1u);
    fixture.Click(5u, MK_CONTROL);
    RequireTreeIds(fixture.Selected(), {2u, 6u}, "the multi-selection the menus start from");

    // A right-click on a selected row keeps the selection for the command; any other row is selected alone.
    Require(tree.OnMouseDown(fixture.host, fixture.RowPoint(5u), true, 0u), "a right-click on a selected row is handled");
    Require(log.contextMenuCount == 1u && log.lastContextMenuItemId == 6u, "the menu opens for the row under the pointer");
    RequireTreeIds(fixture.Selected(), {2u, 6u}, "a right-click on a selected row keeps the multi-selection");
    Require(tree.GetFocusedItemId() == 6u, "the right-click focuses its row");
    Require(tree.OnMouseDown(fixture.host, fixture.RowPoint(6u), true, 0u), "a right-click on another row is handled");
    Require(log.contextMenuCount == 2u && log.lastContextMenuItemId == 7u, "the menu opens for that row");
    RequireTreeIds(fixture.Selected(), {7u}, "a right-click outside the selection selects its row alone");
    Require(log.selectionSetChangedCount >= 3u, "the delegate heard of the selection the right-click made");

    // The expander expands without touching the selection.
    fixture.Click(1u);
    fixture.Click(6u, MK_CONTROL);
    RequireTreeIds(fixture.Selected(), {2u, 7u}, "the selection before the expander");
    const std::optional<D2D1_RECT_F> rect = tree.GetVisibleItemHitRect(3u);
    Require(rect.has_value(), "the group row has a hit rectangle");
    const TreeItemLayoutMetrics metrics = tree.GetItemLayoutMetrics(fixture.host, 3u);
    Require(metrics.hasExpander, "the group row has an expander");
    const size_t setChanges = log.selectionSetChangedCount;
    Require(tree.OnMouseDown(
                fixture.host,
                D2D1::Point2F((metrics.expanderRect.left + metrics.expanderRect.right) * 0.5f, (metrics.expanderRect.top + metrics.expanderRect.bottom) * 0.5f),
                false,
                MK_CONTROL),
            "the expander is pressed");
    static_cast<void>(tree.OnMouseUp(fixture.host, fixture.RowPoint(3u), false, MK_CONTROL));
    Require(log.toggleCount == 1u && log.lastToggledItemId == 4u, "the expander asks for the expansion of its row");
    RequireTreeIds(fixture.Selected(), {2u, 7u}, "the expander leaves the selection alone, even with Ctrl held");
    Require(log.selectionSetChangedCount == setChanges && tree.GetFocusedItemId() == 4u, "the expander moves the focus only");

    // A double-click activates; with Ctrl or Shift it leaves the selection alone, without them it selects the row.
    const size_t invokedBefore = log.invokedCount;
    Require(tree.OnMouseDoubleClick(fixture.host, fixture.RowPoint(6u), false, MK_CONTROL), "a Ctrl+double-click is handled");
    Require(log.invokedCount == invokedBefore + 1u, "the double-click invokes the row");
    RequireTreeIds(fixture.Selected(), {2u, 7u}, "a Ctrl+double-click cannot toggle the row the first click added off again");
    Require(tree.OnMouseDoubleClick(fixture.host, fixture.RowPoint(6u), false, 0u), "a double-click is handled");
    RequireTreeIds(fixture.Selected(), {7u}, "a plain double-click selects its row alone");
}

void TestTreeSelectionSettersAndModeSwitchKeepTheSelectionCoherent()
{
    using namespace DxUi;

    TreeSelectionFixture fixture(FlatTreeItems(6u));
    Tree& tree                 = *fixture.tree;
    RecordingTreeDelegate& log = fixture.delegate;

    // The list keeps the rows it names, in the model's order; the last one it names is the focused row and the anchor.
    tree.SetSelectedItemIds(std::vector<uint64_t>{2u, 99u, 5u, 2u});
    RequireTreeIds(fixture.Selected(), {2u, 5u}, "a list of ids selects the rows that exist, in the model's order, once each");
    Require(tree.GetFocusedItemId() == 2u, "the last listed row that exists is the focused row");
    Require(fixture.Key(VK_DOWN, MK_SHIFT), "Shift+Down is handled");
    RequireTreeIds(fixture.Selected(), {2u, 3u}, "the range starts at the focused row");
    tree.SetSelectedItemIds({});
    Require(fixture.Selected().empty() && ! tree.GetFocusedItemId().has_value(), "an empty list clears the selection and the focus");
    tree.SetSelectedItemIds(std::vector<uint64_t>{77u});
    Require(fixture.Selected().empty() && ! tree.GetFocusedItemId().has_value(), "a list of rows that do not exist selects nothing");

    // SetSelectedItemId selects one row; SetFocusedItemId moves only the focus.
    tree.SetSelectedItemIds(std::vector<uint64_t>{1u, 3u, 4u});
    tree.SetFocusedItemId(6u);
    RequireTreeIds(fixture.Selected(), {1u, 3u, 4u}, "moving the focus keeps the selection");
    Require(tree.GetFocusedItemId() == 6u && tree.GetSelectedItemId() == 4u, "moving focus preserves the multi-selection's selected value");
    tree.SetSelectedItemId(2u);
    RequireTreeIds(fixture.Selected(), {2u}, "SetSelectedItemId selects one row alone");
    tree.SetSelectedItemId(std::nullopt);
    Require(fixture.Selected().empty(), "SetSelectedItemId with no row clears the selection");

    // Turning multi-select off keeps the focused row if it is selected, else the last selected one, else nothing.
    tree.SetSelectedItemIds(std::vector<uint64_t>{1u, 3u, 4u});
    tree.SetFocusedItemId(3u);
    tree.SetMultiSelectEnabled(false);
    RequireTreeIds(fixture.Selected(), {3u}, "off keeps the focused row when it is selected");
    tree.SetMultiSelectEnabled(true);
    RequireTreeIds(fixture.Selected(), {3u}, "on starts from the selected row");
    tree.SetSelectedItemIds(std::vector<uint64_t>{1u, 3u, 4u});
    tree.SetFocusedItemId(2u);
    tree.SetMultiSelectEnabled(false);
    RequireTreeIds(fixture.Selected(), {4u}, "off keeps the last selected row when the focused one is not selected");
    tree.SetMultiSelectEnabled(true);
    tree.SetSelectedItemIds(std::vector<uint64_t>{1u, 3u});
    tree.RequestRemoveVisibleItemFromSelection(0u);
    tree.RequestRemoveVisibleItemFromSelection(2u);
    Require(fixture.Selected().empty() && tree.GetFocusedItemId() == 3u, "removing the last selected row leaves the focus where it was");
    tree.SetMultiSelectEnabled(false);
    Require(fixture.Selected().empty() && ! tree.GetSelectedItemId().has_value(), "off with nothing selected selects nothing");
    Require(log.selectionSetChangedCount == 3u, "only the Shift+Down and the two removals reported a set");
}

void TestTreeSingleClickCaptureTransferMayRetireTheTree()
{
    using namespace DxUi;
    const HWND activeBefore = GetActiveWindow();
    Require(GetCapture() == nullptr, "the test thread starts without native capture");
    struct CaptureState
    {
        WindowHost* target{};
        bool armed{};
        unsigned notifications{};
    } state;
    MutableTreeModel model;
    AttachedHostWindow window;
    AttachedHostWindow previous;
    state.target = &window.Host();
    model.SetVisibleItems({TreeItemData{.id = 10u, .text = L"General"}});
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
    tree->SetModel(&model);
    tree->SetInvokeOnSingleClick(true);
    window.Host().SetRoot(std::move(root));
    // The press below focuses an already-logical, non-text owner; no native
    // focus transfer or foreground input is needed to exercise capture handoff.
    window.Host().SetFocusControl(tree, false);
    const auto lifetime = GetControlLifetimeToken(*tree);
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: repository maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class PreviousCaptureOwner final : public Panel
    {
    public:
        explicit PreviousCaptureOwner(CaptureState& state) noexcept : _state(state)
        {
        }
        void OnCaptureLost(ControlHost&) override
        {
            if (! _state.armed)
                return;
            _state.armed = false;
            ++_state.notifications;
            _state.target->SetRoot(std::make_unique<Panel>());
        }

    private:
        CaptureState& _state;
    };
#pragma warning(pop)
    auto previousRoot  = std::make_unique<PreviousCaptureOwner>(state);
    auto* captureOwner = previousRoot.get();
    previousRoot->SetBounds(D2D1::RectF(0.0f, 0.0f, 80.0f, 80.0f));
    previous.Host().SetRoot(std::move(previousRoot));
    previous.Host().CaptureMouse(captureOwner);
    const auto releaseOwnedCapture = wil::scope_exit([&]() noexcept
    {
        const HWND captured = GetCapture();
        if (captured == previous.Hwnd() || captured == window.Hwnd())
            static_cast<void>(ReleaseCapture());
    });
    Require(GetCapture() == previous.Hwnd(), "the previous owned HWND holds native capture without activation");
    state.armed = true;
    Require(tree->OnMouseDown(window.Host(), D2D1::Point2F(60.0f, 16.0f), false, 0u), "single-click capture handoff is handled");
    Require(state.notifications == 1u && lifetime.expired() && window.Host().GetRoot() != nullptr,
            "native capture-lost notification replaces the root before the original press returns");
    Require(window.Host().GetCapturedControl() == nullptr && GetCapture() != window.Hwnd(), "retirement clears the original tree's capture");
    Require(GetActiveWindow() == activeBefore, "capture handoff does not activate either owned test window");
}

// A tree press or double click on an item that focuses the tree, given a focus callback that replaces every control,
// touches the destroyed tree no further (AddressSanitizer catches one that does).
void TestTreeInputLeavesATreeTheFocusCallbackDestroyed()
{
    using namespace DxUi;
    MutableTreeModel model;
    model.SetVisibleItems({TreeItemData{.id = 10u, .text = L"General"}, TreeItemData{.id = 20u, .text = L"Viewers"}});
    RecordingTreeDelegate delegate;
    const auto add = [&](Panel& root)
    {
        auto* tree = root.AddChild<Tree>();
        tree->SetBounds(D2D1::RectF(0.0f, 40.0f, 240.0f, 200.0f));
        tree->SetModel(&model);
        tree->SetDelegate(&delegate);
        return tree;
    };
    const auto firstItem = [](Control& tree) { return D2D1::Point2F(60.0f, tree.GetBounds().top + 8.0f); };
    RequireFocusReplacementLeavesControlAlone(
        "Tree press", add, [&](WindowHost& host, Control& tree) { static_cast<void>(tree.OnMouseDown(host, firstItem(tree), false, 0u)); });
    RequireFocusReplacementLeavesControlAlone(
        "Tree double click", add, [&](WindowHost& host, Control& tree) { static_cast<void>(tree.OnMouseDoubleClick(host, firstItem(tree), false, 0u)); });
}

// A delegate that reacts to the selection elsewhere in the window, as a Delete command enabling its toolbar button does.
class ToolbarTogglingTreeDelegate final : public DxUi::ITreeDelegate
{
public:
    void OnTreeSelectionChanged(uint64_t) override
    {
        ++selectionChanged;
        if (toolbarButton)
            toolbarButton->SetEnabled(! toolbarButton->IsEnabled());
    }

    void OnTreeSelectionSetChanged(std::span<const uint64_t>) override
    {
        ++setChanged;
    }

    void OnTreeFocusedItemChanged(DxUi::Tree&, std::optional<uint64_t>) override
    {
        ++focusChanged;
    }

    void OnTreeContextMenu(uint64_t itemId, POINT) override
    {
        ++contextMenus;
        lastContextMenuItemId = itemId;
    }

    DxUi::Button* toolbarButton    = nullptr;
    size_t selectionChanged        = 0u;
    size_t setChanged              = 0u;
    size_t focusChanged            = 0u;
    size_t contextMenus            = 0u;
    uint64_t lastContextMenuItemId = 0u;
};

class ToolbarTreeFixture final
{
public:
    ToolbarTreeFixture()
    {
        auto root = std::make_unique<DxUi::Panel>();
        tree      = root->AddChild<DxUi::Tree>();
        button    = root->AddChild<DxUi::Button>(std::wstring(L"Delete"));
        tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 200.0f));
        button->SetBounds(D2D1::RectF(250.0f, 0.0f, 340.0f, 30.0f));
        model.SetVisibleItems(FlatTreeItems(6u));
        tree->SetModel(&model);
        tree->SetDelegate(&delegate);
        tree->SetMultiSelectEnabled(true);
        host.SetRoot(std::move(root));
        static_cast<DxUi::Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 220.0f));
    }

    ToolbarTreeFixture(const ToolbarTreeFixture&)            = delete;
    ToolbarTreeFixture& operator=(const ToolbarTreeFixture&) = delete;
    ToolbarTreeFixture(ToolbarTreeFixture&&)                 = delete;
    ToolbarTreeFixture& operator=(ToolbarTreeFixture&&)      = delete;

    [[nodiscard]] D2D1_POINT_2F RowPoint(size_t visibleIndex) const
    {
        const std::optional<D2D1_RECT_F> rect = tree->GetVisibleItemHitRect(visibleIndex);
        Require(rect.has_value(), "the row has a hit rectangle");
        return D2D1::Point2F((rect->left + rect->right) * 0.5f, (rect->top + rect->bottom) * 0.5f);
    }

    DxUi::WindowHost host;
    MutableTreeModel model;
    ToolbarTogglingTreeDelegate delegate;
    DxUi::Tree* tree     = nullptr;
    DxUi::Button* button = nullptr;
};

// CR-5 of the 10 October review: a callback that changes another control (and so the host's layout epoch) used to end the
// rest of the gesture, losing its later reports, its context menu and the UI Automation result.
void TestTreeGesturesContinueWhenACallbackChangesAnotherControl()
{
    ToolbarTreeFixture fixture;
    fixture.delegate.toolbarButton = fixture.button;
    Require(fixture.tree->OnKeyDown(fixture.host, VK_DOWN, 0u), "Down is handled");
    Require(fixture.delegate.selectionChanged == 1u && fixture.delegate.setChanged == 1u && fixture.delegate.focusChanged == 1u,
            "Down reports the primary, the set and the focus although the first report changed a toolbar button");

    Require(fixture.tree->RequestSelectVisibleItem(3u), "a UI Automation Select succeeds although its callback changed a toolbar button");
    Require(fixture.tree->IsItemSelected(4u) && fixture.delegate.setChanged == 2u && fixture.delegate.focusChanged == 2u,
            "the Select reports the set and the focus");
    Require(fixture.tree->RequestAddVisibleItemToSelection(5u) && fixture.tree->IsItemSelected(6u),
            "a UI Automation AddToSelection succeeds although its callback changed a toolbar button");

    Require(fixture.tree->OnMouseDown(fixture.host, fixture.RowPoint(1u), true, 0u), "a right-click on another row is handled");
    Require(fixture.tree->IsItemSelected(2u) && fixture.delegate.contextMenus == 1u && fixture.delegate.lastContextMenuItemId == 2u,
            "a right-click selects its row and opens that row's menu although the selection callback changed a toolbar button");

    fixture.tree->SetReorderEnabled(true);
    Require(fixture.tree->OnMouseDown(fixture.host, fixture.RowPoint(4u), false, 0u), "a press on another row is handled");
    Require(fixture.tree->IsItemSelected(5u) && fixture.host.GetCapturedControl() == fixture.tree,
            "a press selects its row and arms the row drag although the selection callback changed a toolbar button");
    static_cast<void>(fixture.tree->OnMouseUp(fixture.host, fixture.RowPoint(4u), false, 0u));
}

void TestTreeClickSurvivesAFocusHandlerThatChangesAnotherControl()
{
    {
        ToolbarTreeFixture fixture;
        fixture.host.SetOnFocusChanged([&](DxUi::Control* focused)
        {
            if (focused == fixture.tree)
                fixture.button->SetEnabled(false);
        });
        Require(fixture.tree->OnMouseDown(fixture.host, fixture.RowPoint(2u), false, 0u), "the first click into the tree is handled");
        Require(fixture.tree->IsItemSelected(3u) && ! fixture.button->IsEnabled(),
                "the first click selects its row although the focus handler disabled a toolbar button");
    }
    {
        // A focus handler that moves the tree itself consumes the click: the row now under the pointer is not the one aimed at.
        ToolbarTreeFixture fixture;
        fixture.host.SetOnFocusChanged([&](DxUi::Control* focused)
        {
            if (focused == fixture.tree)
                fixture.tree->SetBounds(D2D1::RectF(0.0f, 40.0f, 240.0f, 200.0f));
        });
        Require(fixture.tree->OnMouseDown(fixture.host, fixture.RowPoint(2u), false, 0u), "the click into the moved tree is handled");
        Require(fixture.tree->GetSelectedItemIds().empty() && fixture.delegate.selectionChanged == 0u,
                "a focus handler that moved the tree consumes the click instead of selecting another row");
    }
    {
        // So does one that refreshes the rows in place, leaving another item where the pointer was aimed.
        ToolbarTreeFixture fixture;
        fixture.host.SetOnFocusChanged([&](DxUi::Control* focused)
        {
            if (focused != fixture.tree)
                return;
            std::vector<DxUi::TreeItemData> reversed = FlatTreeItems(6u);
            std::reverse(reversed.begin(), reversed.end());
            fixture.model.SetVisibleItems(std::move(reversed));
            fixture.tree->NotifyDataChanged();
        });
        Require(fixture.tree->OnMouseDown(fixture.host, fixture.RowPoint(1u), false, 0u), "the click into the refreshed tree is handled");
        Require(fixture.tree->GetSelectedItemIds().empty() && fixture.delegate.selectionChanged == 0u,
                "a focus handler that put another item under the pointer consumes the click");
    }
}

[[noreturn]] __declspec(noinline) void TreeFocusDelegateThrowOrigin(const std::runtime_error& error)
{
    controlFatalOriginMarker.store(214u, std::memory_order_relaxed);
    throw error;
}
void TreeFocusDelegateFixture(bool fatalChild)
{
    using namespace DxUi;
    class ThrowingFocusDelegate final : public ITreeDelegate
    {
    public:
        bool fail{};
        __declspec(noinline) void OnTreeFocusedItemChanged(Tree& /*sender*/, std::optional<uint64_t> /*itemId*/) override
        {
            if (fail)
            {
                const std::runtime_error error("focus failure");
                TreeFocusDelegateThrowOrigin(error);
            }
        }
    };

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    Tree* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 160.0f));
    MutableTreeModel model;
    model.SetVisibleItems(FlatTreeItems(4u));
    ThrowingFocusDelegate delegate;
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);
    host.SetRoot(std::move(root));
    if (fatalChild)
    {
        delegate.fail = true;
        (void)tree->RequestFocusVisibleItem(2u);
        return;
    }
    Require(DxUiFailureTests::ExpectFatalChild(L"tree-focus-delegate-throw"), "focus delegate exception terminates its owned child");
    Require(tree->RequestFocusVisibleItem(2u), "a healthy focus request succeeds");
    Require(tree->GetFocusedItemId() == 3u, "the focus still moved to the requested item");
}
void TestTreeFocusRequestContainsAThrowingDelegate()
{
    TreeFocusDelegateFixture(false);
}
template <unsigned Scenario> void TreeCallbackFailureChild()
{
    if constexpr (Scenario <= 2u)
        TreeSelectionGetterFixture(Scenario);
    else
        TreeFocusDelegateFixture(true);
}
[[maybe_unused]] const bool treeCallbackFailureChildrenRegistered =
    DxUiFailureTests::RegisterFatalChildCase({L"tree-selection-getter-throw", "TreeSelectionGetterThrowOrigin", TreeCallbackFailureChild<1u>}) &&
    DxUiFailureTests::RegisterFatalChildCase({L"tree-refresh-getter-throw", "TreeSelectionGetterThrowOrigin", TreeCallbackFailureChild<2u>}) &&
    DxUiFailureTests::RegisterFatalChildCase({L"tree-focus-delegate-throw", "TreeFocusDelegateThrowOrigin", TreeCallbackFailureChild<3u>});

// The usual delegate publishes an expansion with NotifyDataChanged before it returns; the rows still slide open.
void TestTreeExpansionAnimatesWhenTheDelegatePublishes()
{
    using namespace DxUi;

    class PublishingTreeDelegate final : public ITreeDelegate
    {
    public:
        PublishingTreeDelegate(MutableTreeModel& model, Tree*& tree) noexcept : _model(&model), _tree(&tree)
        {
        }

        void OnTreeToggleExpanded(uint64_t itemId, bool expanded) override
        {
            ++toggles;
            Require(itemId == 1u, "the folder is toggled");
            if (refuse)
            {
                // The application declines (the folder cannot be read) and publishes its rows unchanged.
                (*_tree)->NotifyDataChanged();
                return;
            }
            std::vector<TreeItemData> items{TreeItemData{.id = 1u, .text = L"Folder", .hasChildren = true, .expanded = expanded}};
            if (expanded)
            {
                items.push_back(TreeItemData{.id = 2u, .parentId = 1u, .text = L"Child one", .depth = 1u});
                items.push_back(TreeItemData{.id = 3u, .parentId = 1u, .text = L"Child two", .depth = 1u});
            }
            items.push_back(TreeItemData{.id = 4u, .text = L"Other"});
            _model->SetVisibleItems(std::move(items));
            (*_tree)->NotifyDataChanged();
        }

        size_t toggles = 0u;
        bool refuse    = false;

    private:
        MutableTreeModel* _model;
        Tree** _tree;
    };

    WindowHost host;
    EnableMotionForTest(host);
    auto root  = std::make_unique<Panel>();
    Tree* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 160.0f));
    MutableTreeModel model;
    model.SetVisibleItems({TreeItemData{.id = 1u, .text = L"Folder", .hasChildren = true, .expanded = false}, TreeItemData{.id = 4u, .text = L"Other"}});
    PublishingTreeDelegate delegate(model, tree);
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 180.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(14, 16), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(14, 16), handled));
    Require(handled && delegate.toggles == 1u && model.GetVisibleItemCount() == 4u, "the expander click expands the folder through its delegate");
    Require(tree->DebugGetExpansionAnimationItemId() == 1u, "the published expansion slides the folder's rows open");
    // W5.5: a collapse at the expansion's own instant would leave the rows where they are (nothing has moved yet), so the
    // expansion lands first; the collapse then starts from rest.
    static_cast<void>(tree->Tick(host, host.GetAnimationTickMs() + 5'000u));
    Require(! tree->DebugGetExpansionAnimationItemId().has_value(), "the expansion lands");

    Require(tree->RequestExpandedState(0u, false), "a UI Automation Collapse succeeds when the delegate publishes it");
    Require(delegate.toggles == 2u && model.GetVisibleItemCount() == 2u, "the collapse reaches the delegate");
    Require(tree->DebugGetExpansionAnimationItemId() == 1u, "the published collapse slides the folder's rows closed");

    // Reduced motion schedules no frames: an expansion stands at once instead of starting a transition nothing advances.
    ThemePalette reduced  = host.GetTheme();
    reduced.reducedMotion = true;
    // Under the Reduce form a glide is a movement: an expansion and a collapse land at once too, and ask for no frame.
    reduced.reducedMotionForm = MotionMode::Reduce;
    host.SetTheme(reduced);
    for (const bool expand : {true, false})
    {
        Require(tree->RequestExpandedState(0u, expand) && model.GetVisibleItemCount() == (expand ? 4u : 2u), "the change reaches the delegate under Reduce");
        Require(! tree->DebugGetExpansionAnimationItemId().has_value(), "the Reduce form starts no row transition");
        Require(tree->DebugGetExpanderProgress(1u, expand, host.GetAnimationTickMs()) == (expand ? 1.0f : 0.0f), "and shows the chevron at its end");
        Require(! tree->Tick(host, host.GetAnimationTickMs()), "and asks for no frame");
    }
    delegate.toggles          = 2u;
    reduced.reducedMotionForm = MotionMode::Remove;
    host.SetTheme(reduced);
    Require(tree->RequestExpandedState(0u, true) && model.GetVisibleItemCount() == 4u, "the expansion reaches the delegate under reduced motion");
    Require(! tree->DebugGetExpansionAnimationItemId().has_value(), "reduced motion starts no row transition");

    // A delegate that publishes a refusal makes the request fail, so a UI Automation Collapse reports it.
    delegate.refuse = true;
    Require(! tree->RequestExpandedState(0u, false), "a collapse the delegate refused and published fails");
    Require(delegate.toggles == 4u && model.GetVisibleItemCount() == 4u, "the refused collapse reached the delegate and changed nothing");
}

// Large models retain expansion semantics without capturing animation rows or leaving a tick loop.
void TestTreeLargeExpansionSkipsAnimation()
{
    using namespace DxUi;
    class Delegate final : public ITreeDelegate
    {
    public:
        Delegate(MutableTreeModel& model, Tree& tree) : model(model), tree(tree)
        {
        }
        Delegate(const Delegate&)            = delete;
        Delegate& operator=(const Delegate&) = delete;
        Delegate(Delegate&&)                 = delete;
        Delegate& operator=(Delegate&&)      = delete;
        void OnTreeToggleExpanded(uint64_t id, bool expanded) override
        {
            Require(id == 1u, "the large tree toggles the requested row");
            ++toggles;
            auto items           = FlatTreeItems(5000u);
            items[0].hasChildren = true;
            items[0].expanded    = expanded;
            model.SetVisibleItems(std::move(items));
            tree.NotifyDataChanged();
        }
        MutableTreeModel& model;
        Tree& tree;
        size_t toggles{};
    };
    WindowHost host;
    EnableMotionForTest(host);
    auto root  = std::make_unique<Panel>();
    Tree* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 160.0f));
    MutableTreeModel model;
    auto items           = FlatTreeItems(5000u);
    items[0].hasChildren = true;
    model.SetVisibleItems(std::move(items));
    Delegate delegate(model, *tree);
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);
    host.SetRoot(std::move(root));
    tree->SetSelectedItemId(4u);
    const size_t captures = tree->DebugGetExpansionCaptureCount();
    Require(tree->RequestExpandedState(0u, true), "large expansion succeeds");
    TreeItemData item;
    model.GetVisibleItem(0u, item);
    Require(item.expanded && delegate.toggles == 1u && tree->IsItemSelected(4u), "expansion commits once and preserves selection");
    Require(tree->RequestExpandedState(0u, false), "large collapse succeeds");
    model.GetVisibleItem(0u, item);
    Require(! item.expanded && delegate.toggles == 2u && tree->IsItemSelected(4u), "collapse commits once and preserves selection");
    Require(tree->DebugGetExpansionCaptureCount() == captures && ! tree->DebugGetExpansionAnimationItemId(), "neither operation captures animation rows");
    // W5.5: no row cap. These toggles move no row (the count stays 5,000), so nothing glides; the chevron still turns, as
    // any toggle's does, and its ticks end with it: none is asked once it has landed.
    Require(! tree->Tick(host, host.GetAnimationTickMs() + 1'000u), "large expansion and collapse do not leave an animation tick loop");
}

void TestTreeRefreshTypeaheadAndWheelBoundaries()
{
    using namespace DxUi;
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    Tree* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 100.0f));
    MutableTreeModel model;
    auto items    = FlatTreeItems(30u);
    items[0].text = L"Alpha";
    items[1].text = L"Alpine";
    items[2].text = L"Beta";
    model.SetVisibleItems(std::move(items));
    RecordingTreeDelegate delegate;
    tree->SetModel(&model);
    tree->SetDelegate(&delegate);
    host.SetRoot(std::move(root));
    tree->SetSelectedItemId(1u);
    Require(tree->OnChar(host, L'a', 0u) && tree->GetSelectedItemId() == 2u, "first character cycles to the next matching item");
    Require(tree->OnChar(host, L'l', 0u) && tree->GetSelectedItemId() == 2u, "longer prefix keeps the current matching item");
    Require(tree->OnChar(host, L'p', 0u) && tree->GetSelectedItemId() == 2u && delegate.selectionChangedCount == 1u,
            "prefix extension does not oscillate or notify a second selection");
    const auto point = D2D1::Point2F(100.0f, 50.0f);
    Require(tree->OnMouseWheel(host, point, -120.0f, 0u), "wheel moves the tree away from its selection");
    SettleScrollMotionForTest(host, *tree);
    const float scroll = tree->DebugGetVerticalScrollDip();
    Require(scroll > 0.0f, "tree is scrolled away from the focused row");
    tree->NotifyDataChanged();
    Require(tree->DebugGetVerticalScrollDip() == scroll, "model refresh clamps without revealing an old selection");
    while (tree->OnMouseWheel(host, point, -120.0f, 0u))
    {
    }
    Require(! tree->OnMouseWheel(host, point, -60.0f, 0u), "wheel bubbles at the lower extent even for a partial detent");
}

void TestTreeInitialActionReportsSelection()
{
    using namespace DxUi;
    TreeSelectionFixture fixture(FlatTreeItems(3u), std::nullopt);
    Require(fixture.Key(VK_RETURN), "first Return is handled");
    RequireTreeIds(fixture.Selected(), {1u}, "first action selects the first row");
    Require(fixture.delegate.selectionChangedCount == 1u && fixture.delegate.lastSelectedItemId == 1u,
            "the initial selection is reported once before invocation");
}

void TestTreeSetDelegateAndDisableSingleClickReleaseCapture()
{
    using namespace DxUi;

    TreeSelectionFixture fixture(
        {TreeItemData{.id = 10u, .text = L"Folder", .hasChildren = true, .expanded = false}, TreeItemData{.id = 20u, .text = L"File"}});
    fixture.tree->SetInvokeOnSingleClick(true);
    const std::optional<D2D1_RECT_F> row = fixture.tree->GetVisibleItemHitRect(0u);
    Require(row.has_value(), "single-click fixture row has hit rect");
    const TreeItemLayoutMetrics metrics = fixture.tree->GetItemLayoutMetrics(fixture.host, 0u);
    const D2D1_POINT_2F point           = D2D1::Point2F(metrics.expanderRect.right + 6.0f, (row->top + row->bottom) * 0.5f);

    // Case 1: SetDelegate clears armed single-click gesture and releases capture.
    Require(fixture.tree->OnMouseDown(fixture.host, point, false, 0u) && fixture.host.GetCapturedControl() == fixture.tree,
            "single-click arm acquires capture");
    decltype(fixture.delegate) replacement;
    fixture.tree->SetDelegate(&replacement);
    Require(fixture.host.GetCapturedControl() == nullptr, "DXUI-SM-07 SetDelegate releases single-click capture");
    static_cast<void>(fixture.tree->OnMouseUp(fixture.host, point, false, 0u));
    Require(replacement.invokedCount == 0u && fixture.delegate.invokedCount == 0u, "DXUI-SM-07 SetDelegate prevents stale release invocation");

    // Case 2: SetInvokeOnSingleClick(false) clears armed single-click gesture and releases capture.
    fixture.tree->SetDelegate(&fixture.delegate);
    Require(fixture.tree->OnMouseDown(fixture.host, point, false, 0u) && fixture.host.GetCapturedControl() == fixture.tree,
            "single-click re-arms capture before disabling");
    fixture.tree->SetInvokeOnSingleClick(false);
    Require(fixture.host.GetCapturedControl() == nullptr, "DXUI-SM-07 SetInvokeOnSingleClick(false) releases capture");
    static_cast<void>(fixture.tree->OnMouseUp(fixture.host, point, false, 0u));
    Require(fixture.delegate.invokedCount == 0u, "DXUI-SM-07 disabling single-click prevents stale release invocation");
}

#include "Controls.Tests.TreeAsyncRows.h"
#include "Controls.Tests.TreeLookup.h"
#include "Controls.Tests.TreeVirtualRows.h"
} // namespace

void RunTreeTests()
{
    // W2.6: every Tree test runs with the id index verified against the model's own lookup and leaves no difference.
    const ScopedTreeIdLookup verified(DxUi::Tree::DebugIdLookup::Verified);
    const size_t mismatchesBefore = DxUi::Tree::DebugGetIdLookupMismatchCount();
    RunTreeLookupTests();
    RunTreeVirtualRowsTests();
    RunTreeAsyncRowsTests();
    DXUI_RUN_TEST(TestTreeGrowingViewportClampsScrollAndSelectionSettersInvalidate);
    DXUI_RUN_TEST(TestTreeGesturesContinueWhenACallbackChangesAnotherControl);
    DXUI_RUN_TEST(TestTreeClickSurvivesAFocusHandlerThatChangesAnotherControl);
    DXUI_RUN_TEST(TestTreeRefreshTypeaheadAndWheelBoundaries);
    DXUI_RUN_TEST(TestTreeInitialActionReportsSelection);
    DXUI_RUN_TEST(TestTreeSetDelegateAndDisableSingleClickReleaseCapture);
    DXUI_RUN_TEST(TestTreeExpansionAnimatesWhenTheDelegatePublishes);
    DXUI_RUN_TEST(TestTreeLargeExpansionSkipsAnimation);
    DXUI_RUN_TEST(TestTreeNominalTextBoxDrawsTheSamePixelsOnWindowHost);
    DXUI_RUN_TEST(TestTreeFocusRequestContainsAThrowingDelegate);
    DXUI_RUN_TEST(TestTreePointerRechecksTheModelAfterFocusCallbacks);
    DXUI_RUN_TEST(TestTreeUnhandledKeysLeaveAnEmptySelectionAlone);
    DXUI_RUN_TEST(TestTreeInputLeavesATreeTheFocusCallbackDestroyed);
    DXUI_RUN_TEST(TestTreeSingleClickCaptureTransferMayRetireTheTree);
    DXUI_RUN_TEST(TestTreeLocalizedEmptyStateRepaintsWithoutSelectionChange);
    DXUI_RUN_TEST(TestTreeIconFontAndReorderReleaseEdgeCases);
    DXUI_RUN_TEST(TestTreePointerSelectionNotifiesDelegate);
    DXUI_RUN_TEST(TestTreeDragReorderReportsDropAndEscapeCancels);
    DXUI_RUN_TEST(TestTreeDragReorderRejectsItsOwnSubtreeAndFollowsModelChanges);
    DXUI_RUN_TEST(TestTreeMultiRowDragRejectsEverySelectedSubtree);
    DXUI_RUN_TEST(TestTreeExpanderClickRequestsToggle);
    DXUI_RUN_TEST(TestTreeSingleClickReleaseRevalidatesSelectionCallbackRefresh);
    DXUI_RUN_TEST(TestTreeSingleClickInvokeIsOptInAndLeavesExpanderAndEnterSemanticsIntact);
    DXUI_RUN_TEST(TestTreeExpanderReResolvesStableItemAfterSelectionReorder);
    DXUI_RUN_TEST(TestTreeSelectionDelegateCanReplaceRootSafely);
    DXUI_RUN_TEST(TestTreePaintStopsAfterModelGetterReplacesRoot);
    DXUI_RUN_TEST(TestTreeSelectionAndReconciliationStopAfterModelGetterReplacesModel);
    DXUI_RUN_TEST(TestTreeSelectionDelegateReplacingModelStopsOuterNotifications);
    DXUI_RUN_TEST(TestTreeFailedReconciliationPreservesSelection);
    DXUI_RUN_TEST(TestTreeKeyboardRightAndLeftHandleExpansionAndParentTraversal);
    DXUI_RUN_TEST(TestTreeTypeaheadSelectsVisibleMatch);
    DXUI_RUN_TEST(TestTreeTypeaheadFallsBackToSingleCharacterAfterPrefixMiss);
    DXUI_RUN_TEST(TestTypeaheadUsesInvariantCaseMappingUnderTurkishLocale);
    DXUI_RUN_TEST(TestTreeDoubleClickInvokesLeafItem);
    DXUI_RUN_TEST(TestTreePageDownAdvancesByVisibleRows);
    DXUI_RUN_TEST(TestTreePageUpRetreatsByVisibleRows);
    DXUI_RUN_TEST(TestTreeHomeAndEndNavigateToBoundaries);
    DXUI_RUN_TEST(TestTreePageAndBoundaryKeysClampAtExtremes);
    DXUI_RUN_TEST(TestTreeMouseWheelScrollAffectsLaterHitTesting);
    DXUI_RUN_TEST(TestTreeScrollbarThumbGutterDragThroughWindowHost);
    DXUI_RUN_TEST(TestTreeLargeWheelDeltaUsesFullMagnitude);
    DXUI_RUN_TEST(TestTreeAccumulatesPartialWheelDelta);
    DXUI_RUN_TEST(TestTreeKeepsExactRowsBeyondFloatPrecision);
    DXUI_RUN_TEST(TestTreeTouchPanFollowsTheContactAndATapSelects);
    DXUI_RUN_TEST(TestTreeSidewaysSwipeIsNoTap);
    DXUI_RUN_TEST(TestTreeDetachedMidPanTakesTheNextPress);
    DXUI_RUN_TEST(TestTreeTapThatStopsAFlingSelectsNothing);
    DXUI_RUN_TEST(TestTreeReorderDropFollowsTheWheelSpring);
    DXUI_RUN_TEST(TestTreeWheelScrollsTheUsersLinesPerNotch);
    DXUI_RUN_TEST(TestTreeWheelSpringRunsOnTheHostsFrames);
    DXUI_RUN_TEST(TestTreeScrollbarFeedbackFollowsHoverAndDragState);
    DXUI_RUN_TEST(TestTreeDoubleClicksWithoutARowMeaningActAsPresses);
    DXUI_RUN_TEST(TestTreeRowsStraddlingTheViewportEdgesPaintOnlyInsideIt);
    DXUI_RUN_TEST(TestTreeFocusVisualsRespectKeyboardFocusVisibilityAndHighContrast);
    DXUI_RUN_TEST(TestTreeSelectedRowUsesRainbowOnlyInRainbowMode);
    DXUI_RUN_TEST(TestTreeNotifyDataChangedClearsMissingSelection);
    DXUI_RUN_TEST(TestTreeRightClickInvokesContextMenuForHitItem);
    DXUI_RUN_TEST(TestTreeKeyboardContextMenuBringsOffscreenSelectionIntoViewBeforeAnchoring);
    DXUI_RUN_TEST(TestTreeLayoutMetricsReserveSpaceForIconAndBadge);
    DXUI_RUN_TEST(TestTreeLayoutMetricsOmitOptionalAdornmentRectsWhenUnused);
    DXUI_RUN_TEST(TestTreeRowMetricsClampToSegoeVariableBodyLineHeight);
    DXUI_RUN_TEST(TestTreeCompactDensityShrinksRowMetrics);
    DXUI_RUN_TEST(TestTreeHoveredClippedTextShowsFullTextTooltip);
    DXUI_RUN_TEST(TestTreeTooltipMovesWithinRowDoNotInvalidate);
    DXUI_RUN_TEST(TestTreeMultiSelectIsOptInAndSingleSelectIsUnchanged);
    DXUI_RUN_TEST(TestTreeCtrlAndShiftClickBuildTheSelectionInVisibleOrder);
    DXUI_RUN_TEST(TestTreeCtrlAndShiftClickThroughTheHostMessages);
    DXUI_RUN_TEST(TestTreeKeyboardExtendsTogglesAndSelectsAll);
    DXUI_RUN_TEST(TestTreeKeyboardGesturesThroughTheHostMessages);
    DXUI_RUN_TEST(TestTreeKeyboardGesturesStartFromTheFirstRowWhenNothingIsFocused);
    DXUI_RUN_TEST(TestTreeGroupKeysFollowTheModifierRulesAndLeaveTheSelectionWhenTheyExpand);
    DXUI_RUN_TEST(TestTreeSelectionCallbacksFireOncePerChangeAndSeeTheFinishedSelection);
    DXUI_RUN_TEST(TestDisabledTreeRejectsPublicSelectionAndExpansionRequests);
    DXUI_RUN_TEST(TestTreeSingleSelectionKeepsFocusSeparateAndSupportsOptionalRemoval);
    DXUI_RUN_TEST(TestTreeIdempotentAddPreservesFocusAndSelectAllKeepsItsPrimary);
    DXUI_RUN_TEST(TestTreeSelectAllStopsWhenSelectionCallbackReplacesItsDelegate);
    DXUI_RUN_TEST(TestTreeRightToLeftMirrorsTheExpanderHitTarget);
    DXUI_RUN_TEST(TestTreeSelectionSetCallbackMayDestroyTheTree);
    DXUI_RUN_TEST(TestTreeMultiSelectionSurvivesModelChangesExpandCollapseAndScrolling);
    DXUI_RUN_TEST(TestTreeMultiSelectPaintsEverySelectedRowWithTheSelectionColors);
    DXUI_RUN_TEST(TestTreeDragReorderKeepsItsSourceAndTheMultiSelection);
    DXUI_RUN_TEST(TestTreeMultiSelectContextMenuExpanderAndDoubleClickKeepTheSelectionRules);
    DXUI_RUN_TEST(TestTreeSelectionSettersAndModeSwitchKeepTheSelectionCoherent);
    DXUI_RUN_TEST(TestTreeTypographyOverrideValidatesAtomically);
    DXUI_RUN_TEST(TestTreeFramelessOutlinePreservesModelAndKeyboardExpansion);
    DXUI_RUN_TEST(TestTreeInactiveSelectionUsesNormalTextAndLegibleChrome);
    Require(DxUi::Tree::DebugGetIdLookupMismatchCount() == mismatchesBefore + g_deliberateTreeLookupMismatches,
            "no Tree test met a model whose id index answered differently from its own lookup");
}
