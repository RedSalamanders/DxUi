#include "Embedded.Tests.EmbeddedUiaBridge.h"
#include "Support.Tests.SelectionEventInterruption.h"
#include "Support.Tests.UiaTestClient.h"
#if DXUI_ENABLE_DIAGNOSTICS
#include "Controls/DxUi.Internal.h"
#endif

#include <string_view>

// An embedded view whose only control is a Tree or a Grid, exposed to UI Automation through an application window (see
// Embedded.Tests.EmbeddedUiaBridge.h), and a UI Automation client of that window: the walk from the application's element through the view's
// root and its control to the control's items and back, and the selection events the view raises itself when the application
// publishes a change (a tree's single selection or multi-selection, a grid's rows). The embedded host never collapses its root
// into the control (its root element is the application element's child, and the control's elements have it for their parent),
// so these tests guard the chain the window host's collapsed root must match, and they prove the harness: a client that hears
// the events an embedded view raises, and walks the tree its providers expose.

class EmbeddedTreeModel final : public DxUi::ITreeModel
{
public:
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return 3u;
    }

    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
    {
        static constexpr const wchar_t* kNames[] = {L"Général", L"Volets", L"Afficheurs"};
        item.id                                  = visibleIndex + 1u;
        item.text                                = kNames[visibleIndex];
    }
};

class EmbeddedStatusGridModel final : public DxUi::IGridModel
{
public:
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return 3u;
    }

    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 2u;
    }

    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t columnIndex) const override
    {
        DxUi::GridColumnDesc column;
        column.id       = columnIndex == 0u ? L"name" : L"status";
        column.title    = columnIndex == 0u ? L"Nom" : L"État";
        column.widthDip = 120.0f;
        return column;
    }

    void GetCellData(size_t rowIndex, size_t columnIndex, DxUi::GridCellData& cell) const override
    {
        static constexpr const wchar_t* kNames[]    = {L"Alpha", L"Beta", L"Gamma"};
        static constexpr const wchar_t* kStatuses[] = {L"Prête", L"Occupée", L"Libre"};
        cell.kind                                   = DxUi::GridCellKind::Text;
        cell.text                                   = columnIndex == 0u ? kNames[rowIndex] : kStatuses[rowIndex];
    }

    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
    {
        return rowId < 3u ? std::optional<size_t>(static_cast<size_t>(rowId)) : std::nullopt;
    }
};

// Thirty numbered rows in one column, "Ligne 1" to "Ligne 30", whose stable ids are their indices.
class EmbeddedNumberedGridModel final : public DxUi::IGridModel
{
public:
    static constexpr size_t kRows = 30u;

    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return kRows;
    }

    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 1u;
    }

    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t /*columnIndex*/) const override
    {
        DxUi::GridColumnDesc column;
        column.id       = L"name";
        column.title    = L"Nom";
        column.widthDip = 200.0f;
        return column;
    }

    void GetCellData(size_t rowIndex, size_t /*columnIndex*/, DxUi::GridCellData& cell) const override
    {
        cell.kind = DxUi::GridCellKind::Text;
        cell.text = L"Ligne " + std::to_wstring(rowIndex + 1u);
    }

    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
    {
        return rowId < kRows ? std::optional<size_t>(static_cast<size_t>(rowId)) : std::nullopt;
    }
};

// A client of the application's window, with the expectations a test makes of what it sees. `application` is the application's
// element, whose only child is the view's root element.
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class EmbeddedClientWalk final
{
public:
    EmbeddedClientWalk(EmbeddedUiaTest::Bridge& bridge, UiaTest::Subscription subscription = {})
        : client(bridge.Hwnd(), std::move(subscription), [&bridge] { bridge.Pump(); }),
          application(client.Root())
    {
    }

    // An expectation of what the client sees: a failed one first reports the tree it walks and the events it heard.
    void Expect(bool condition, const char* text)
    {
        if (! condition)
        {
            std::cerr << "    [UIA] the client walks from the application's element:\n";
            for (const wchar_t unit : client.Dump(application, 4))
                std::cerr << (unit < 0x80 ? static_cast<char>(unit) : '?');
            client.PrintEvents();
        }
        Check(condition, text);
    }

    [[nodiscard]] std::wstring Name(UiaTest::ElementId element)
    {
        return client.Describe(element).name;
    }

    [[nodiscard]] std::vector<std::wstring> Names(const std::vector<UiaTest::ElementId>& elements)
    {
        std::vector<std::wstring> names;
        for (const UiaTest::ElementId element : elements)
            names.push_back(Name(element));
        return names;
    }

    // The names of `element` and of what follows it by next (or previous) sibling.
    [[nodiscard]] std::vector<std::wstring> Walk(std::optional<UiaTest::ElementId> element, UiaTest::Direction direction)
    {
        std::vector<std::wstring> names;
        for (size_t guard = 0u; element && guard < 64u; ++guard)
        {
            names.push_back(Name(*element));
            element = client.Navigate(*element, direction);
        }
        return names;
    }

    [[nodiscard]] bool HasParent(UiaTest::ElementId element, UiaTest::ElementId parent)
    {
        const std::optional<UiaTest::ElementId> found = client.Navigate(element, UiaTest::Direction::Parent);
        return found && client.Same(*found, parent);
    }

    // Requires that the client heard `expected`, no more and no less, for a step: what UiaTest::HearSelectionEvents returned.
    void ExpectHeard(const std::vector<std::wstring>& heard, std::vector<std::wstring> expected, const char* step)
    {
        expected = UiaTest::SortedEvents(std::move(expected));
        if (heard == expected)
            return;
        const std::string message =
            std::string(step) + ": the client heard" + UiaTest::DescribeEventList(heard) + ", not" + UiaTest::DescribeEventList(expected);
        Expect(false, message.c_str());
    }

    UiaTest::Client client;
    UiaTest::ElementId application;
};
#pragma warning(pop)

// A prepared view of one control, attached to an application window.
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
struct EmbeddedSingleControlView final
{
    template <typename Control> EmbeddedSingleControlView(GraphicsFixture& gpu, std::unique_ptr<Control> control, std::wstring_view name)
    {
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), pool), "pool for the single-control view");
        Hr(view.Attach(pool, StoppedTestClock()), "single-control view");
        control->SetBounds(D2D1::RectF(0, 0, 240, 96));
        control->SetAccessibleName(std::wstring(name));
        view.Controls().SetRoot(std::move(control));
        Hr(view.Prepare(320, 160, 96), "prepare the single-control view");
    }

    std::shared_ptr<DxUi::GraphicsDevice> pool;
    DxUi::EmbeddedHost view;
};
#pragma warning(pop)

// The elements of a view's tree as its providers hand them out: the root's first child, then its next siblings.
static wil::com_ptr_nothrow<IRawElementProviderFragment> EmbeddedFirstChild(IRawElementProviderFragment& parent)
{
    wil::com_ptr_nothrow<IRawElementProviderFragment> child;
    Hr(parent.Navigate(NavigateDirection_FirstChild, child.put()), "a provider navigates to its first child");
    Check(bool(child), "a provider has a first child");
    return child;
}

static wil::com_ptr_nothrow<IRawElementProviderFragment> EmbeddedNextSibling(IRawElementProviderFragment& element)
{
    wil::com_ptr_nothrow<IRawElementProviderFragment> sibling;
    Hr(element.Navigate(NavigateDirection_NextSibling, sibling.put()), "a provider navigates to its next sibling");
    Check(bool(sibling), "a provider has a next sibling");
    return sibling;
}

static std::wstring EmbeddedElementName(IRawElementProviderFragment& element)
{
    wil::com_ptr_nothrow<IRawElementProviderSimple> simple;
    Hr(element.QueryInterface(IID_PPV_ARGS(simple.put())), "an element is a simple provider");
    VARIANT name{};
    VariantInit(&name);
    const auto clearName = wil::scope_exit([&] { VariantClear(&name); });
    Hr(simple->GetPropertyValue(UIA_NamePropertyId, &name), "an element has a name");
    Check(name.vt == VT_BSTR, "the name of an element is a string");
    return name.bstrVal ? std::wstring(name.bstrVal, SysStringLen(name.bstrVal)) : std::wstring{};
}

static std::function<bool(const UiaTest::HeardEvent&)> EmbeddedHeardEvent(EVENTID eventId, long controlType, std::wstring name)
{
    return [=](const UiaTest::HeardEvent& heard)
    {
        return heard.kind == UiaTest::EventKind::Automation && heard.id == static_cast<long>(eventId) && heard.controlType == controlType && heard.name == name;
    };
}

static std::function<bool(const UiaTest::HeardEvent&)> EmbeddedHeardProperty(PROPERTYID propertyId, long controlType, std::wstring name, std::wstring value)
{
    return [=](const UiaTest::HeardEvent& heard)
    {
        return heard.kind == UiaTest::EventKind::Property && heard.id == static_cast<long>(propertyId) && heard.controlType == controlType &&
               heard.name == name && heard.value == value;
    };
}

// What an application does after it changed a view's controls: repaints them (the view prepares) and publishes the change, whose
// events the view raises then. The selection setters are silent, so the view is told to repaint.
static void PublishEmbeddedView(EmbeddedSingleControlView& test, EmbeddedUiaTest::Bridge& bridge, const char* text)
{
    test.view.Controls().Invalidate();
    Check(test.view.Prepare(320, 160, 96) == S_OK, text);
    Check(bridge.Update() == S_OK, text);
}

// A click on a prepared view at a point in its DIPs, which are its pixels at 96 DPI, with the modifiers of the press (MK_CONTROL,
// MK_SHIFT).
static void ClickEmbeddedView(DxUi::EmbeddedHost& view, D2D1_POINT_2F point, UINT modifiers = 0u)
{
    Check(view.DispatchPointer({DxUi::PointerAction::Down, point.x, point.y, modifiers}), "the view takes a press");
    static_cast<void>(view.DispatchPointer({DxUi::PointerAction::Up, point.x, point.y, modifiers}));
}

__declspec(noinline) static void TestEmbeddedSingleTreeIsNavigableFromTheApplicationsElement(GraphicsFixture& gpu)
{
    using UiaTest::Direction;
    EmbeddedTreeModel model;
    auto control = std::make_unique<DxUi::Tree>();
    control->SetModel(&model);
    control->SetSelectedItemId(2u);
    EmbeddedSingleControlView test(gpu, std::move(control), L"Catégories");
    EmbeddedUiaTest::Bridge bridge(test.view, 320, 160);
    Hr(bridge.Attach(), "attach the single-tree view to the application window");
    EmbeddedClientWalk walk(bridge);
    walk.Expect(walk.client.Describe(walk.application).controlType == UIA_PaneControlTypeId, "the client reaches the application's element");

    const std::optional<UiaTest::ElementId> viewRoot = walk.client.Navigate(walk.application, Direction::FirstChild);
    walk.Expect(viewRoot && walk.client.Describe(*viewRoot).controlType == UIA_PaneControlTypeId && walk.HasParent(*viewRoot, walk.application),
                "the view's root element is the application element's child");
    const std::optional<UiaTest::ElementId> tree = viewRoot ? walk.client.Navigate(*viewRoot, Direction::FirstChild) : std::nullopt;
    walk.Expect(tree && walk.client.Describe(*tree).controlType == UIA_TreeControlTypeId && walk.HasParent(*tree, *viewRoot),
                "the tree's element is the view's root element's child");

    const std::vector<std::wstring> items{L"Général", L"Volets", L"Afficheurs"};
    const std::vector<std::wstring> reversed{L"Afficheurs", L"Volets", L"Général"};
    const std::optional<UiaTest::ElementId> first = walk.client.Navigate(*tree, Direction::FirstChild);
    walk.Expect(first && walk.Name(*first) == items.front(), "the first child of the tree's element is its first item");
    const std::optional<UiaTest::ElementId> last = walk.client.Navigate(*tree, Direction::LastChild);
    walk.Expect(last && walk.Name(*last) == items.back(), "the last child of the tree's element is its last item");
    walk.Expect(walk.Walk(first, Direction::NextSibling) == items, "the items follow one another by next sibling");
    walk.Expect(walk.Walk(last, Direction::PreviousSibling) == reversed, "the items follow one another by previous sibling");
    const std::vector<UiaTest::ElementId> children = walk.client.Children(*tree);
    walk.Expect(walk.Names(children) == items, "a search of the tree element's children finds its items");
    for (const UiaTest::ElementId item : children)
    {
        walk.Expect(walk.client.Describe(item).controlType == UIA_TreeItemControlTypeId, "a child of the tree's element is a tree item");
        walk.Expect(walk.HasParent(item, *tree), "the parent of a tree item is the tree's element");
        const std::optional<UiaTest::ElementId> container = walk.client.SelectionContainer(item);
        walk.Expect(container && walk.client.Same(*container, *tree), "the selection container of a tree item is the tree's element");
    }
    const std::vector<UiaTest::ElementId> selection = walk.client.Selection(*tree);
    walk.Expect(selection.size() == 1u && walk.Name(selection.front()) == L"Volets" && walk.HasParent(selection.front(), *tree),
                "the selected item the tree's element reports is a child of that element");
}

__declspec(noinline) static void TestEmbeddedSingleGridIsNavigableFromTheApplicationsElement(GraphicsFixture& gpu)
{
    using UiaTest::Direction;
    EmbeddedStatusGridModel model;
    auto control = std::make_unique<DxUi::Grid>();
    control->SetModel(&model);
    EmbeddedSingleControlView test(gpu, std::move(control), L"Résultats");
    EmbeddedUiaTest::Bridge bridge(test.view, 320, 160);
    Hr(bridge.Attach(), "attach the single-grid view to the application window");
    EmbeddedClientWalk walk(bridge);

    const std::optional<UiaTest::ElementId> viewRoot = walk.client.Navigate(walk.application, Direction::FirstChild);
    walk.Expect(viewRoot && walk.HasParent(*viewRoot, walk.application), "the view's root element is the application element's child");
    const std::optional<UiaTest::ElementId> grid = viewRoot ? walk.client.Navigate(*viewRoot, Direction::FirstChild) : std::nullopt;
    walk.Expect(grid && walk.client.Describe(*grid).controlType == UIA_DataGridControlTypeId && walk.HasParent(*grid, *viewRoot),
                "the grid's element is the view's root element's child");

    const std::vector<std::wstring> parts{L"Nom", L"État", L"Alpha | Prête", L"Beta | Occupée", L"Gamma | Libre"};
    const std::vector<std::wstring> reversed(parts.rbegin(), parts.rend());
    const std::optional<UiaTest::ElementId> first = walk.client.Navigate(*grid, Direction::FirstChild);
    walk.Expect(first && walk.Name(*first) == L"Nom", "the first child of the grid's element is its first header");
    const std::optional<UiaTest::ElementId> last = walk.client.Navigate(*grid, Direction::LastChild);
    walk.Expect(last && walk.Name(*last) == L"Gamma | Libre", "the last child of the grid's element is its last row");
    walk.Expect(walk.Walk(first, Direction::NextSibling) == parts, "the headers and the rows follow one another by next sibling");
    walk.Expect(walk.Walk(last, Direction::PreviousSibling) == reversed, "the rows and the headers follow one another by previous sibling");
    const std::vector<UiaTest::ElementId> children = walk.client.Children(*grid);
    walk.Expect(walk.Names(children) == parts, "a search of the grid element's children finds its headers and rows");
    for (const UiaTest::ElementId child : children)
        walk.Expect(walk.HasParent(child, *grid), "the parent of a grid header or row is the grid's element");

    const UiaTest::ElementId row                = children[3];
    const std::vector<UiaTest::ElementId> cells = walk.client.Children(row);
    walk.Expect(walk.Names(cells) == std::vector<std::wstring>({L"Beta", L"Occupée"}), "a grid row's children are its cells");
    for (const UiaTest::ElementId cell : cells)
    {
        walk.Expect(walk.HasParent(cell, row), "the parent of a grid cell is its row");
        const std::optional<UiaTest::ElementId> containing = walk.client.ContainingGrid(cell);
        walk.Expect(containing && walk.client.Same(*containing, *grid), "the containing grid of a grid cell is the grid's element");
    }
}

// The events a view of a tree with a single selection raises itself when the application publishes a change, as a client
// subscribed to the application's window hears them: the tree taking the keyboard focus the application reports, then its
// selection moved by a click, a key and the application (the item becomes selected, which says that the other left the selection,
// and each item whose state changed reports its IsSelected change) and cleared (the item is removed).
__declspec(noinline) static void TestEmbeddedSingleTreeEventsReachAClientSubscribedToTheApplicationsWindow(GraphicsFixture& gpu)
{
    {
        EmbeddedTreeModel model;
        auto control     = std::make_unique<DxUi::Tree>();
        DxUi::Tree* tree = control.get();
        control->SetModel(&model);
        EmbeddedSingleControlView test(gpu, std::move(control), L"Catégories");
        EmbeddedUiaTest::Bridge bridge(test.view, 320, 160);
        Hr(bridge.Attach(), "attach the single-tree view to the application window");
        UiaTest::Subscription subscription = UiaTest::SelectionEventsSubscription();
        subscription.properties.push_back(UIA_HasKeyboardFocusPropertyId);
        subscription.structure = true;
        subscription.focus     = true;
        EmbeddedClientWalk walk(bridge, std::move(subscription));

        // What the view raises when it publishes a change: the tree takes the focus, and the application reports it has the window's.
        test.view.Controls().SetFocusControl(tree);
        Hr(test.view.Prepare(320, 160, 96), "prepare the focused tree");
        Hr(bridge.Update(), "publish the focused tree");
        walk.Expect(walk.client.WaitForEvent(EmbeddedHeardProperty(UIA_HasKeyboardFocusPropertyId, UIA_TreeControlTypeId, L"Catégories", L"true")),
                    "a client subscribed to the application's window hears the tree take the keyboard focus");
        walk.Expect(walk.client.WaitForEvent([](const UiaTest::HeardEvent& heard)
        { return heard.kind == UiaTest::EventKind::Focus && heard.controlType == UIA_TreeControlTypeId && heard.name == L"Catégories"; }),
                    "a client hears the focus change the view raises for its tree");
    }
    // UI Automation can deliver duplicate callbacks asynchronously.
    // Seed each predecessor before subscribing so no previous transition can
    // contribute events to the next action's exact event oracle.
    const auto item       = [](std::wstring_view what, std::wstring_view name) { return std::wstring(what) + L" TreeItem '" + std::wstring(name) + L"'"; };
    const auto transition = [&](std::optional<uint64_t> predecessor, unsigned operation, size_t expected, std::vector<std::wstring> events, const char* step)
    {
        EmbeddedTreeModel model;
        auto control = std::make_unique<DxUi::Tree>();
        auto* tree   = control.get();
        tree->SetModel(&model);
        if (predecessor)
            tree->SetSelectedItemId(predecessor);
        EmbeddedSingleControlView test(gpu, std::move(control), L"Catégories");
        test.view.Controls().SetFocusControl(tree);
        Hr(test.view.Prepare(320, 160, 96), "prepare independently seeded selection");
        EmbeddedUiaTest::Bridge bridge(test.view, 320, 160);
        Hr(bridge.Attach(), "attach independently seeded selection");
        EmbeddedClientWalk walk(bridge, UiaTest::SelectionEventsSubscription());
        const auto heard = UiaTest::HearSelectionEvents(walk.client,
                                                        expected,
                                                        [&]
        {
            if (operation == 0u)
            {
                const auto rect = tree->GetVisibleItemHitRect(2u);
                Check(rect.has_value(), "the tree has a rectangle for the item");
                ClickEmbeddedView(test.view, D2D1::Point2F((rect->left + rect->right) * 0.5f, (rect->top + rect->bottom) * 0.5f));
            }
            else if (operation == 1u)
                Check(test.view.DispatchKey(VK_UP, true), "the tree takes Up");
            else if (operation == 2u)
                tree->SetSelectedItemId(1u);
            else
                tree->SetSelectedItemId(std::nullopt);
            PublishEmbeddedView(test, bridge, step);
        });
        walk.ExpectHeard(heard, std::move(events), step);
    };
    transition(std::nullopt, 0u, 2u, {item(L"Selected", L"Afficheurs"), item(L"IsSelected:true", L"Afficheurs")}, "a click on an item of an empty selection");
    transition(3u, 1u, 3u, {item(L"Selected", L"Volets"), item(L"IsSelected:true", L"Volets"), item(L"IsSelected:false", L"Afficheurs")}, "Up");
    transition(2u,
               2u,
               3u,
               {item(L"Selected", L"Général"), item(L"IsSelected:true", L"Général"), item(L"IsSelected:false", L"Volets")},
               "the application selecting an item");
    transition(1u, 3u, 2u, {item(L"Removed", L"Général"), item(L"IsSelected:false", L"Général")}, "the application clearing the selection");
}
// Queue embedded TreeItem status changes while delivery is held. Distinct item IDs keep their events separate, repeated updates
// to one ID coalesce from the original to the latest value, and a removed ID is pruned before its queued event is delivered.
#if DXUI_ENABLE_DIAGNOSTICS
__declspec(noinline) static void TestEmbeddedTreeBadgeStatusNotificationsArePerItemCoalescedAndPruned(GraphicsFixture& gpu)
{
    class BadgeModel final : public DxUi::ITreeModel
    {
    public:
        explicit BadgeModel(std::vector<DxUi::TreeItemData> items) : _items(std::move(items))
        {
        }

        [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
        {
            return _items.size();
        }

        void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
        {
            item = _items.at(visibleIndex);
        }

        void SetItems(std::vector<DxUi::TreeItemData> items)
        {
            _items = std::move(items);
        }

    private:
        std::vector<DxUi::TreeItemData> _items;
    };

    using DxUi::TreeItemData;
    const auto rows = [](std::wstring alphaStatus, std::wstring betaStatus, std::wstring gammaStatus, uint64_t gammaId = 3u)
    {
        return std::vector<TreeItemData>{TreeItemData{.id = 1u, .text = L"Alpha", .badgeText = std::move(alphaStatus)},
                                         TreeItemData{.id = 2u, .text = L"Beta", .badgeText = std::move(betaStatus)},
                                         TreeItemData{.id = gammaId, .text = L"Gamma", .badgeText = std::move(gammaStatus)}};
    };
    BadgeModel model(rows(L"A0", L"B0", L"C0"));
    auto control = std::make_unique<DxUi::Tree>();
    control->SetModel(&model);
    EmbeddedSingleControlView test(gpu, std::move(control), L"Status tree");
    EmbeddedUiaTest::Bridge bridge(test.view, 320, 160);
    Hr(bridge.Attach(false, 0x5452454542414447ull), "attach the embedded badge-status Tree");

    UiaTest::Subscription subscription;
    subscription.properties = {UIA_ItemStatusPropertyId, UIA_NamePropertyId};
    subscription.structure  = true;
    EmbeddedClientWalk walk(bridge, std::move(subscription));
    const auto viewRoot = walk.client.Navigate(walk.application, UiaTest::Direction::FirstChild);
    Check(viewRoot.has_value(), "the embedded badge-status view has its root");
    const auto treeElement = walk.client.Navigate(viewRoot.value(), UiaTest::Direction::FirstChild);
    Check(treeElement.has_value(), "the embedded badge-status root has its Tree");
    const auto initialItems = walk.client.Children(treeElement.value());
    Check(initialItems.size() == 3u, "the embedded badge-status client sees three TreeItems before indexing them");
    walk.Expect(walk.Names(initialItems) == std::vector<std::wstring>{L"Alpha", L"Beta", L"Gamma"}, "the embedded badge-status TreeItems keep their names");
    walk.Expect(walk.client.StringProperty(initialItems[0], UIA_ItemStatusPropertyId) == L"A0" &&
                    walk.client.StringProperty(initialItems[1], UIA_ItemStatusPropertyId) == L"B0" &&
                    walk.client.StringProperty(initialItems[2], UIA_ItemStatusPropertyId) == L"C0",
                "the embedded TreeItem providers expose their initial badge status");
    static_cast<void>(walk.client.WaitOutTheStream());
    const auto renameMark = walk.client.Mark();
    auto renamed          = rows(L"A0", L"B0", L"C0");
    renamed[0u].text      = L"Renamed Alpha";
    model.SetItems(renamed);
    PublishEmbeddedView(test, bridge, "publish an in-place legacy TreeItem rename");
    walk.Expect(walk.client.WaitUntil(UiaTest::Client::kNotificationDeadlineMs,
                                      [&]
    {
        const auto events = walk.client.DistinctSince(renameMark);
        return std::ranges::any_of(events,
                                   [](const UiaTest::HeardEvent& event)
        {
            return event.kind == UiaTest::EventKind::Property && event.id == UIA_NamePropertyId && event.controlType == UIA_TreeItemControlTypeId &&
                   event.value == L"Renamed Alpha";
        });
    }),
                "embedded client hears the existing item's changed Name");
    walk.Expect(walk.Name(initialItems[0u]) == L"Renamed Alpha", "the renamed embedded TreeItem retains its identity and new name");
    model.SetItems(rows(L"A0", L"B0", L"C0"));
    PublishEmbeddedView(test, bridge, "restore the legacy TreeItem name for status cases");
    static_cast<void>(walk.client.WaitOutTheStream());
    const auto matchesStatus = [](const UiaTest::HeardEvent& event, std::wstring_view name, std::wstring_view value)
    {
        return event.kind == UiaTest::EventKind::Property && event.id == UIA_ItemStatusPropertyId && event.controlType == UIA_TreeItemControlTypeId &&
               event.name == name && event.value == value;
    };
    const size_t statusOnlyMark = walk.client.Mark();
    model.SetItems(rows(L"A-status-only", L"B-status-only", L"C0"));
    PublishEmbeddedView(test, bridge, "publish badge statuses with unchanged TreeItem identities");
    walk.Expect(walk.client.WaitUntil(UiaTest::Client::kNotificationDeadlineMs,
                                      [&]
    {
        return walk.client.Count([&](const UiaTest::HeardEvent& event) { return matchesStatus(event, L"Alpha", L"A-status-only"); }) != 0u &&
               walk.client.Count([&](const UiaTest::HeardEvent& event) { return matchesStatus(event, L"Beta", L"B-status-only"); }) != 0u;
    }),
                "both status-only changes reach the subscribed embedded client");
    static_cast<void>(walk.client.WaitOutTheStream());
    const auto statusOnlyEvents = walk.client.DistinctSince(statusOnlyMark);
    walk.Expect(std::ranges::none_of(statusOnlyEvents, [](const UiaTest::HeardEvent& event) { return event.kind == UiaTest::EventKind::Structure; }),
                "embedded badge-only publication does not raise a Tree structure event");
    const size_t mark = walk.client.Mark();

    model.SetItems(rows(L"A-first", L"B-first", L"C0"));
    PublishEmbeddedView(test, bridge, "publish the first distinct per-row statuses before holding delivery");
    walk.Expect(walk.client.WaitUntil(UiaTest::Client::kNotificationDeadlineMs,
                                      [&]
    {
        return walk.client.Count([&](const UiaTest::HeardEvent& event) { return matchesStatus(event, L"Alpha", L"A-first"); }) != 0u &&
               walk.client.Count([&](const UiaTest::HeardEvent& event) { return matchesStatus(event, L"Beta", L"B-first"); }) != 0u;
    }),
                "both distinct first statuses arrive within the ordinary notification deadline");
    static_cast<void>(walk.client.WaitOutTheStream());
    const size_t heldMark = walk.client.Mark();

    wil::unique_event entered(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    wil::unique_event release(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    Check(entered && release, "embedded badge-status delivery gate events exist");
    DxUi::DebugSetAccessibilityPropertyDeliveryGateForTest(&test.view.Controls(), entered.get(), release.get());
    auto clearGate = wil::scope_exit([&]() noexcept
    {
        SetEvent(release.get());
        DxUi::DebugSetAccessibilityPropertyDeliveryGateForTest(nullptr, nullptr, nullptr);
    });

    // Rows are queued separately, so a worker may extract the first row before the next one is enqueued.
    // Hold one unrelated active event; the two rows under test then remain pending together until release.
    model.SetItems(rows(L"A-first", L"B-first", L"C-inflight"));
    PublishEmbeddedView(test, bridge, "hold a single unrelated status batch before queuing the coalescing cases");
    Check(WaitForSingleObject(entered.get(), 10000u) == WAIT_OBJECT_0, "the unrelated embedded property batch reaches the delivery gate");

    model.SetItems(rows(L"A-middle", L"B-middle", L"C-stale"));
    PublishEmbeddedView(test, bridge, "queue same-row status updates and a soon-to-be-removed row");
    model.SetItems(rows(L"A-final", L"B-final", L"C-stale"));
    PublishEmbeddedView(test, bridge, "coalesce each row to its latest queued status");
    model.SetItems({TreeItemData{.id = 1u, .text = L"Alpha", .badgeText = L"A-final"},
                    TreeItemData{.id = 2u, .text = L"Beta", .badgeText = L"B-final"},
                    TreeItemData{.id = 30u, .text = L"Gamma", .badgeText = L"Replacement"}});
    PublishEmbeddedView(test, bridge, "remove the queued Gamma ID and add a different ID at that visible slot");
    const auto heldEvents = walk.client.DistinctSince(heldMark);
    walk.Expect(std::ranges::none_of(heldEvents,
                                     [](const UiaTest::HeardEvent& event)
    { return event.kind == UiaTest::EventKind::Property && event.id == UIA_ItemStatusPropertyId; }),
                "the client hears no embedded ItemStatus property before the held batch is released");

    SetEvent(release.get());
    DxUi::DebugSetAccessibilityPropertyDeliveryGateForTest(nullptr, nullptr, nullptr);
    clearGate.release();
    // The artificial gate holds several publications; sanitized runners may need the client request allowance to drain them.
    // The ordinary status-only and first-status notifications above retain their shorter deadline.
    const ULONGLONG batchStarted = GetTickCount64();
    const bool batchArrived      = walk.client.WaitUntil(UiaTest::Client::kRequestAllowanceMs,
                                                         [&]
    {
        return walk.client.Count([&](const UiaTest::HeardEvent& event) { return matchesStatus(event, L"Alpha", L"A-final"); }) != 0u &&
               walk.client.Count([&](const UiaTest::HeardEvent& event) { return matchesStatus(event, L"Beta", L"B-final"); }) != 0u;
    });
    const ULONGLONG batchWaited  = GetTickCount64() - batchStarted;
    if (! batchArrived || batchWaited >= UiaTest::Client::kSlowArrivalMs)
        std::cerr << "    [UIA] held TreeItem status batch " << (batchArrived ? "arrived" : "timed out") << " after " << batchWaited << " ms\n";
    walk.Expect(batchArrived, "the client receives both coalesced final statuses within the held-batch allowance");
    static_cast<void>(walk.client.WaitOutTheStream());
    const auto events      = walk.client.DistinctSince(mark);
    const auto countStatus = [&](std::wstring_view name, std::wstring_view value)
    { return std::ranges::count_if(events, [&](const UiaTest::HeardEvent& event) { return matchesStatus(event, name, value); }); };
    walk.Expect(countStatus(L"Alpha", L"A-first") == 1 && countStatus(L"Beta", L"B-first") == 1,
                "two distinct TreeItems retain their own first queued ItemStatus events");
    walk.Expect(countStatus(L"Alpha", L"A-final") == 1 && countStatus(L"Beta", L"B-final") == 1,
                "same-item updates coalesce to one latest ItemStatus event without crossing item identities");
    walk.Expect(countStatus(L"Alpha", L"A-middle") == 0 && countStatus(L"Beta", L"B-middle") == 0, "superseded same-item statuses are not delivered");
    walk.Expect(countStatus(L"Gamma", L"C-stale") == 0 && countStatus(L"Gamma", L"Replacement") == 0,
                "the removed item's queued status does not leak to the different ID at the same visible slot");
    // C-inflight was extracted before the gate and is outside pending-queue pruning; its eventual delivery is not asserted.
    const auto replacementItems = walk.client.Children(treeElement.value());
    walk.Expect(replacementItems.size() == 3u && walk.client.StringProperty(replacementItems.back(), UIA_ItemStatusPropertyId) == L"Replacement",
                "the replacement TreeItem exposes its own current status after the stale event is pruned");
    std::vector<TreeItemData> burst;
    for (uint64_t id = 100u; id < 130u; ++id)
        burst.push_back(TreeItemData{.id = id, .text = L"Row " + std::to_wstring(id), .badgeText = L"before"});
    model.SetItems(burst);
    PublishEmbeddedView(test, bridge, "publish the large Tree before its badge burst");
    static_cast<void>(walk.client.WaitOutTheStream());
    const auto burstMark = walk.client.Mark();
    for (auto& item : burst)
        item.badgeText = L"after";
    model.SetItems(std::move(burst));
    PublishEmbeddedView(test, bridge, "publish more than the individual Tree status limit");
    walk.Expect(walk.client.WaitUntil(UiaTest::Client::kNotificationDeadlineMs,
                                      [&]
    {
        const auto heard = walk.client.DistinctSince(burstMark);
        return std::ranges::any_of(heard, [](const UiaTest::HeardEvent& event) { return event.kind == UiaTest::EventKind::Structure; });
    }),
                "a large badge burst invalidates the accessible children");
    const auto burstEvents = walk.client.DistinctSince(burstMark);
    walk.Expect(std::ranges::none_of(burstEvents,
                                     [](const UiaTest::HeardEvent& event)
    { return event.kind == UiaTest::EventKind::Property && event.id == UIA_ItemStatusPropertyId; }),
                "a large badge burst does not enqueue per-item status notifications");
    burst.clear();
    for (uint64_t id = 100u; id < 130u; ++id)
        burst.push_back(TreeItemData{.id = id, .text = L"Row " + std::to_wstring(id), .badgeText = L"after"});
    static_cast<void>(walk.client.WaitOutTheStream());
    const auto nameBurstMark = walk.client.Mark();
    for (auto& item : burst)
        item.text += L" renamed";
    model.SetItems(burst);
    PublishEmbeddedView(test, bridge, "publish more than the individual Tree name limit");
    walk.Expect(walk.client.WaitUntil(UiaTest::Client::kNotificationDeadlineMs,
                                      [&]
    {
        const auto heard = walk.client.DistinctSince(nameBurstMark);
        return std::ranges::any_of(heard, [](const UiaTest::HeardEvent& event) { return event.kind == UiaTest::EventKind::Structure; });
    }),
                "a large TreeItem rename burst invalidates children instead of emitting unbounded property events");
    const auto nameBurst = walk.client.DistinctSince(nameBurstMark);
    walk.Expect(std::ranges::none_of(nameBurst,
                                     [](const UiaTest::HeardEvent& event)
    { return event.kind == UiaTest::EventKind::Property && event.id == UIA_NamePropertyId && event.controlType == UIA_TreeItemControlTypeId; }),
                "a large rename burst emits no individual TreeItem Name events");
    ResetEvent(entered.get());
    ResetEvent(release.get());
    DxUi::DebugSetAccessibilityPropertyDeliveryGateForTest(&test.view.Controls(), entered.get(), release.get());
    auto releaseBurstGate = wil::scope_exit([&]() noexcept
    {
        SetEvent(release.get());
        DxUi::DebugSetAccessibilityPropertyDeliveryGateForTest(nullptr, nullptr, nullptr);
    });
    burst[0].badgeText    = L"active";
    model.SetItems(burst);
    PublishEmbeddedView(test, bridge, "hold one TreeItem status event");
    Check(WaitForSingleObject(entered.get(), 10000u) == WAIT_OBJECT_0, "the status delivery reaches its gate");
    for (size_t index = 1u; index < 26u; ++index)
    {
        burst[index].badgeText = L"queued";
        model.SetItems(burst);
        PublishEmbeddedView(test, bridge, "queue distinct TreeItem status events");
    }
    Check(DxUi::DebugCountPendingTreeItemPropertiesForTest(test.view.Controls(), UIA_ItemStatusPropertyId) == 20u,
          "distinct held TreeItem statuses are bounded to twenty pending registrations");
    SetEvent(release.get());
    DxUi::DebugSetAccessibilityPropertyDeliveryGateForTest(nullptr, nullptr, nullptr);
    releaseBurstGate.release();
}
#endif

#if DXUI_ENABLE_DIAGNOSTICS
// A COM registration can dispatch owner work before queue admission. Hold an unrelated active batch so any stale
// admission remains observable in the pending batch instead of disappearing into the worker before the assertion.
__declspec(noinline) static void TestEmbeddedPropertyRegistrationRejectsRetiredControl(GraphicsFixture& gpu)
{
    using namespace DxUi;
    class Model final : public ITreeModel
    {
    public:
        std::wstring status = L"initial";
        std::wstring name   = L"Original row";
        size_t GetVisibleItemCount() const noexcept override
        {
            return 1u;
        }
        void GetVisibleItem(size_t, TreeItemData& item) const override
        {
            item = {.id = 1u, .text = name, .badgeText = status};
        }
    };
    for (unsigned stage = 1u; stage <= 3u; ++stage)
    {
        Model original, replacement;
        replacement.name   = L"Replacement row";
        replacement.status = L"replacement";
        auto controls      = std::make_unique<Panel>();
        auto* const panel  = controls.get();
        auto* tree         = controls->AddChild<Tree>();
        tree->SetBounds(D2D1::RectF(0, 0, 240, 96));
        tree->SetModel(&original);
        EmbeddedSingleControlView test(gpu, std::move(controls), L"Registration retirement");
        EmbeddedUiaTest::Bridge bridge(test.view, 320, 160);
        Hr(bridge.Attach(), "attach property registration retirement view");
        UiaTest::Subscription subscription;
        subscription.properties = {UIA_ItemStatusPropertyId};
        subscription.structure  = true;
        EmbeddedClientWalk walk(bridge, std::move(subscription));
        static_cast<void>(walk.client.WaitOutTheStream());
        const auto mark = walk.client.Mark();
        wil::unique_event entered(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        wil::unique_event release(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        Check(entered && release, "create property retirement delivery gate");
        DebugSetAccessibilityPropertyDeliveryGateForTest(&test.view.Controls(), entered.get(), release.get());
        const auto cleanup = wil::scope_exit([&]() noexcept
        {
            DebugSetAccessibilityPropertyRegistrationHookForTest(nullptr, 0u, nullptr, nullptr);
            SetEvent(release.get());
            DebugSetAccessibilityPropertyDeliveryGateForTest(nullptr, nullptr, nullptr);
        });
        original.status    = L"inflight";
        PublishEmbeddedView(test, bridge, "hold the predecessor's first status event");
        Check(WaitForSingleObject(entered.get(), 10000u) == WAIT_OBJECT_0, "property retirement delivery is held");
        struct Reentry
        {
            EmbeddedSingleControlView* test;
            EmbeddedUiaTest::Bridge* bridge;
            Panel* panel;
            Model* replacement;
            bool invoked = false;
        } reentry{&test, &bridge, panel, &replacement};
        DebugSetAccessibilityPropertyRegistrationHookForTest(&test.view.Controls(),
                                                             stage,
                                                             [](void* context) noexcept
        {
            auto& state   = *static_cast<Reentry*>(context);
            state.invoked = true;
            state.panel->ClearChildren();
            auto* next = state.panel->AddChild<Tree>();
            next->SetModel(state.replacement);
            next->SetBounds(D2D1::RectF(0, 0, 240, 96));
            next->SetAccessibleName(L"Registration replacement");
            PublishEmbeddedView(*state.test, *state.bridge, "publish the reentrant same-path replacement");
        },
                                                             &reentry);
        original.status = L"stale";
        PublishEmbeddedView(test, bridge, "resume a property publication after reentrant replacement");
        Check(reentry.invoked, "each selected registration stage executes its reentrant replacement");
        Check(DebugCountPendingTreeItemPropertiesForTest(test.view.Controls(), UIA_ItemStatusPropertyId) == 0u,
              "the retired control cannot reenter the pending batch after replacement pruned it");
        SetEvent(release.get());
        DebugSetAccessibilityPropertyDeliveryGateForTest(nullptr, nullptr, nullptr);
        const auto viewRoot = walk.client.Navigate(walk.application, UiaTest::Direction::FirstChild);
        Check(viewRoot.has_value(), "replacement view remains navigable");
        auto control = walk.client.Navigate(viewRoot.value(), UiaTest::Direction::FirstChild);
        if (control && walk.client.Describe(control.value()).controlType != UIA_TreeControlTypeId)
            control = walk.client.Navigate(control.value(), UiaTest::Direction::FirstChild);
        Check(control.has_value(), "replacement Tree remains navigable");
        const auto items = walk.client.Children(control.value());
        walk.Expect(items.size() == 1u && walk.Name(items[0]) == L"Replacement row" &&
                        walk.client.StringProperty(items[0], UIA_ItemStatusPropertyId) == L"replacement",
                    "a real client sees the replacement's identity and current status");
        static_cast<void>(walk.client.WaitOutTheStream());
        const auto events = walk.client.DistinctSince(mark);
        walk.Expect(std::ranges::none_of(events,
                                         [](const UiaTest::HeardEvent& event)
        { return event.kind == UiaTest::EventKind::Property && event.id == UIA_ItemStatusPropertyId && event.value == L"stale"; }),
                    "a retired publication never sends its stale value to the real client");
    }
}
#endif

// The events a view of a grid raises itself when the application publishes a change of its selection, as a client subscribed to
// the application's window hears them: a click selects a row, Ctrl+click adds one, Shift+click selects the range from the anchor
// (each row that joined is added and each that left removed), clearing removes the rows, and Ctrl+A is more changes than a client
// is told of one by one, an invalidation of the grid's selection. A cell is a child of its row: an event raised on it reaches the
// client too.
__declspec(noinline) static void TestEmbeddedSingleGridEventsReachAClientSubscribedToTheApplicationsWindow(GraphicsFixture& gpu)
{
    EmbeddedNumberedGridModel model;
    auto control     = std::make_unique<DxUi::Grid>();
    DxUi::Grid* grid = control.get();
    control->SetModel(&model);
    EmbeddedSingleControlView test(gpu, std::move(control), L"Résultats");
    grid->SetBounds(D2D1::RectF(0, 0, 240, 160)); // Four rows on screen.
    Hr(test.view.Prepare(320, 160, 96), "prepare the grid at its full height");
    EmbeddedUiaTest::Bridge bridge(test.view, 320, 160);
    Hr(bridge.Attach(), "attach the single-grid view to the application window");
    EmbeddedClientWalk walk(bridge, UiaTest::SelectionEventsSubscription());

    const auto hear = [&](size_t expected, const char* step, const std::function<void()>& change)
    {
        return UiaTest::HearSelectionEvents(walk.client,
                                            expected,
                                            [&]
        {
            change();
            PublishEmbeddedView(test, bridge, step);
        });
    };
    const auto row   = [](std::wstring_view what, size_t number) { return std::wstring(what) + L" DataItem 'Ligne " + std::to_wstring(number) + L"'"; };
    const auto click = [&](size_t number, UINT modifiers = 0u)
    {
        const std::optional<D2D1_RECT_F> cell = grid->GetVisibleCellRect(number - 1u, 0u);
        Check(cell.has_value(), "the row to click is on screen");
        ClickEmbeddedView(test.view, D2D1::Point2F((cell->left + cell->right) * 0.5f, (cell->top + cell->bottom) * 0.5f), modifiers);
    };
    walk.ExpectHeard(hear(2u, "a click on a row", [&] { click(1u); }), {row(L"Selected", 1u), row(L"IsSelected:true", 1u)}, "a click on a row");
    walk.ExpectHeard(hear(2u, "Ctrl+click", [&] { click(3u, MK_CONTROL); }), {row(L"Added", 3u), row(L"IsSelected:true", 3u)}, "Ctrl+click");
    walk.ExpectHeard(hear(4u, "Shift+click", [&] { click(2u, MK_SHIFT); }),
                     {row(L"Removed", 1u), row(L"IsSelected:false", 1u), row(L"Added", 2u), row(L"IsSelected:true", 2u)},
                     "Shift+click from the last Ctrl+click anchor, Ligne 3");
    walk.ExpectHeard(hear(4u,
                          "clearing the selection",
                          [&]
    {
        grid->GetSelectionModel().Clear();
        grid->NotifyDataChanged();
    }),
                     {row(L"Removed", 2u), row(L"Removed", 3u), row(L"IsSelected:false", 2u), row(L"IsSelected:false", 3u)},
                     "clearing the selection");

    // CR-18 of the 10 October review: an uncached GetItem publishes between two updates. The update after it still raises
    // the selection events pending since the one before, instead of finding nothing new.
    wil::com_ptr_nothrow<IRawElementProviderFragmentRoot> patternRoot;
    Hr(test.view.GetAccessibilityProvider(patternRoot.put()), "the view's root provider for GridPattern");
    wil::com_ptr_nothrow<IRawElementProviderFragment> patternRootFragment;
    Hr(patternRoot.query_to(patternRootFragment.put()), "the view's root is a fragment");
    const auto patternGridElement = EmbeddedFirstChild(*patternRootFragment.get());
    wil::com_ptr_nothrow<IRawElementProviderSimple> patternGridSimple;
    Hr(patternGridElement.query_to(patternGridSimple.put()), "the grid is a simple provider");
    wil::com_ptr_nothrow<IUnknown> gridPatternUnknown;
    Hr(patternGridSimple->GetPatternProvider(UIA_GridPatternId, gridPatternUnknown.put()), "the grid advertises GridPattern");
    wil::com_ptr_nothrow<IGridProvider> gridPattern;
    Hr(gridPatternUnknown.query_to(gridPattern.put()), "the GridPattern provider");
    walk.ExpectHeard(hear(2u,
                          "a click reported after an uncached GetItem",
                          [&]
    {
        click(1u);
        wil::com_ptr_nothrow<IRawElementProviderSimple> offscreen;
        Hr(gridPattern->GetItem(20, 0, offscreen.put()), "an uncached GetItem publishes an offscreen row");
    }),
                     {row(L"Selected", 1u), row(L"IsSelected:true", 1u)},
                     "a click reported after an uncached GetItem");
    walk.ExpectHeard(
        hear(2u, "clearing that selection", [&] { click(1u, MK_CONTROL); }), {row(L"Removed", 1u), row(L"IsSelected:false", 1u)}, "clearing that selection");
    walk.ExpectHeard(hear(1u,
                          "Ctrl+A",
                          [&]
    {
        test.view.Controls().SetFocusControl(grid);
        Check(test.view.DispatchKey('A', true, MK_CONTROL), "the grid takes Ctrl+A");
    }),
                     {L"Invalidated DataGrid 'Résultats'"},
                     "Ctrl+A");

    // A cell is a child of its row: an event raised on it reaches the client too. The grid's children are its header, then its
    // rows: the second row is the third child.
    wil::com_ptr_nothrow<IRawElementProviderFragmentRoot> viewRoot;
    Hr(test.view.GetAccessibilityProvider(viewRoot.put()), "the view's root provider");
    wil::com_ptr_nothrow<IRawElementProviderFragment> viewRootFragment;
    Hr(viewRoot.query_to(viewRootFragment.put()), "the view's root is a fragment");
    const auto gridElement = EmbeddedFirstChild(*viewRootFragment.get());
    auto child             = EmbeddedFirstChild(*gridElement.get());
    for (size_t index = 0u; index < 2u; ++index)
        child = EmbeddedNextSibling(*child.get());
    Check(EmbeddedElementName(*child.get()) == L"Ligne 2", "the view's providers name the grid's second row");
    const auto cell = EmbeddedFirstChild(*child.get());
    wil::com_ptr_nothrow<IRawElementProviderSimple> cellSimple;
    Hr(cell.query_to(cellSimple.put()), "a grid cell is a simple provider");
    Hr(UiaRaiseAutomationEvent(cellSimple.get(), UIA_SelectionItem_ElementSelectedEventId), "raise an event on a grid cell");
    walk.Expect(walk.client.WaitForEvent(EmbeddedHeardEvent(UIA_SelectionItem_ElementSelectedEventId, UIA_TextControlTypeId, L"Ligne 2")),
                "a client subscribed to the application's window hears an event raised on a grid cell");
}

// When the view whose selection events are being raised is hidden (which disconnects its accessibility) or its root replaced, by
// something that runs while they are raised (see UiaTest::SelectionEventInterruption), the raising ends there. Each case adds two
// rows to a selection, four events.
__declspec(noinline) static void TestEmbeddedSelectionEventsEndWhenTheViewLeavesWhileTheyAreRaised(GraphicsFixture& gpu)
{
    const auto run = [&](const char* what, bool replaceTheRoot)
    {
        EmbeddedNumberedGridModel model;
        auto control     = std::make_unique<DxUi::Grid>();
        DxUi::Grid* grid = control.get();
        control->SetModel(&model);
        EmbeddedSingleControlView test(gpu, std::move(control), L"Résultats");
        EmbeddedUiaTest::Bridge bridge(test.view, 320, 160);
        Hr(bridge.Attach(), "attach the grid view to the application window");
        EmbeddedClientWalk walk(bridge, UiaTest::SelectionEventsSubscription()); // A client listens, so the view raises them.
        grid->GetSelectionModel().SetSingle(0u);
        PublishEmbeddedView(test, bridge, "publish a selection of one row");
        std::vector<uint64_t> rows;
        for (uint64_t rowId = 0u; rowId < EmbeddedNumberedGridModel::kRows; ++rowId)
            rows.push_back(rowId);
        auto replacement = std::make_unique<DxUi::Panel>();
        size_t events    = 0u;
        {
            UiaTest::SelectionEventInterruption interruption([&]
            {
                if (replaceTheRoot)
                    test.view.Controls().SetRoot(std::move(replacement));
                else
                    test.view.SetVisible(false);
            });
            grid->GetSelectionModel().SetRange(rows, 0u, 2u);
            test.view.Controls().Invalidate();
            Check(test.view.Prepare(320, 160, 96) == S_OK, "prepare two rows added to the selection");
            static_cast<void>(bridge.Update()); // The grid may be gone by now.
            events = interruption.Events();
        }
        Check(events == 1u, what);
    };
    run("hiding the view while its grid's selection events are raised ends them", false);
    run("replacing the view's root while its grid's selection events are raised ends them", true);
}

// A tree whose rows a test removes: a selected row that leaves it can only be reported as the tree's selection being invalidated.
class EmbeddedShrinkingTreeModel final : public DxUi::ITreeModel
{
public:
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return count;
    }

    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
    {
        static constexpr const wchar_t* kNames[] = {L"Général", L"Volets", L"Afficheurs", L"Barres"};
        item.id                                  = visibleIndex + 1u;
        item.text                                = kNames[visibleIndex];
    }

    size_t count = 4u;
};

// The selection events a multi-select tree's view raises itself, when the application publishes a change (EmbeddedHost::
// UpdateAccessibility), as a client subscribed to the application's window hears them: through the chain from the item to the
// application's element, which the item's events need to reach it.
__declspec(noinline) static void TestEmbeddedMultiSelectTreeRaisesItsSelectionEventsToAClientOfTheApplicationsWindow(GraphicsFixture& gpu)
{
    EmbeddedShrinkingTreeModel model;
    auto control     = std::make_unique<DxUi::Tree>();
    DxUi::Tree* tree = control.get();
    control->SetModel(&model);
    control->SetMultiSelectEnabled(true);
    EmbeddedSingleControlView test(gpu, std::move(control), L"Catégories");
    EmbeddedUiaTest::Bridge bridge(test.view, 320, 160);
    Hr(bridge.Attach(), "attach the multi-select tree view to the application window");
    UiaTest::Subscription subscription;
    subscription.automationEvents = {UIA_SelectionItem_ElementSelectedEventId,
                                     UIA_SelectionItem_ElementAddedToSelectionEventId,
                                     UIA_SelectionItem_ElementRemovedFromSelectionEventId,
                                     UIA_Selection_InvalidatedEventId};
    subscription.properties       = {UIA_SelectionItemIsSelectedPropertyId};
    EmbeddedClientWalk walk(bridge, std::move(subscription));
    // What an application does after it changed the control: repaints it (the view prepares), then publishes the change. The
    // selection setters are silent, so the view is told to repaint; an unchanged view would prepare nothing and publish nothing.
    const auto publish = [&](const char* text)
    {
        test.view.Controls().Invalidate();
        Check(test.view.Prepare(320, 160, 96) == S_OK, text);
        Check(bridge.Update() == S_OK, text);
    };

    // A selection that became one new item is that item being selected.
    tree->SetSelectedItemIds(std::vector<uint64_t>{2u});
    publish("publish a selection of one item");
    walk.Expect(walk.client.WaitForEvent(EmbeddedHeardEvent(UIA_SelectionItem_ElementSelectedEventId, UIA_TreeItemControlTypeId, L"Volets")),
                "a client subscribed to the application's window hears the ElementSelected event the view raises for a tree item");
    walk.Expect(walk.client.WaitForEvent(EmbeddedHeardProperty(UIA_SelectionItemIsSelectedPropertyId, UIA_TreeItemControlTypeId, L"Volets", L"true")),
                "a client hears the IsSelected change the view raises for a tree item that became selected");

    // A publish that changed no selection raises none, though the tree has one. The client hears each event again a moment after
    // the first time, so the stream is waited out (nothing arriving for a second) before and after the publish.
    const auto waitOutTheStream = [&]
    {
        size_t arrived        = walk.client.Events().size();
        ULONGLONG lastArrival = GetTickCount64();
        static_cast<void>(walk.client.WaitUntil(10000u,
                                                [&]
        {
            if (const size_t now = walk.client.Events().size(); now != arrived)
            {
                arrived     = now;
                lastArrival = GetTickCount64();
            }
            return GetTickCount64() - lastArrival >= 1000u;
        }));
        return arrived;
    };
    const size_t heardBefore = waitOutTheStream();
    publish("publish an unchanged selection");
    walk.Expect(waitOutTheStream() == heardBefore, "a publish that changed no selection raises no selection event");

    // An item added to a selection is added, and one taken out is removed.
    Check(tree->RequestAddVisibleItemToSelection(2u), "add the third item to the selection");
    publish("publish an item added to the selection");
    walk.Expect(walk.client.WaitForEvent(EmbeddedHeardEvent(UIA_SelectionItem_ElementAddedToSelectionEventId, UIA_TreeItemControlTypeId, L"Afficheurs")),
                "a client hears the ElementAddedToSelection event the view raises for a tree item");
    Check(tree->RequestRemoveVisibleItemFromSelection(1u), "remove the second item from the selection");
    publish("publish an item removed from the selection");
    walk.Expect(walk.client.WaitForEvent(EmbeddedHeardEvent(UIA_SelectionItem_ElementRemovedFromSelectionEventId, UIA_TreeItemControlTypeId, L"Volets")),
                "a client hears the ElementRemovedFromSelection event the view raises for a tree item");
    walk.Expect(walk.client.WaitForEvent(EmbeddedHeardProperty(UIA_SelectionItemIsSelectedPropertyId, UIA_TreeItemControlTypeId, L"Volets", L"false")),
                "a client hears the IsSelected change the view raises for a tree item that left the selection");

    // A selected item that left the tree cannot be named: the selection of the tree itself is invalidated.
    model.count = 2u;
    tree->NotifyDataChanged();
    publish("publish a selected item that left the tree");
    walk.Expect(walk.client.WaitForEvent(EmbeddedHeardEvent(UIA_Selection_InvalidatedEventId, UIA_TreeControlTypeId, L"Catégories")),
                "a client hears the Selection_Invalidated event the view raises for its tree");
}

__declspec(noinline) static void TestEmbeddedRowFocusChangesReachSubscribedClient(GraphicsFixture& gpu)
{
    const auto heardFocus = [](long type, std::wstring name)
    { return [=](const UiaTest::HeardEvent& event) { return event.kind == UiaTest::EventKind::Focus && event.controlType == type && event.name == name; }; };
    {
        EmbeddedTreeModel model;
        auto control = std::make_unique<DxUi::Tree>();
        auto* tree   = control.get();
        tree->SetModel(&model);
        tree->SetMultiSelectEnabled(true);
        tree->SetSelectedItemIds(std::vector<uint64_t>{1u, 2u});
        tree->SetFocusedItemId(1u);
        EmbeddedSingleControlView test(gpu, std::move(control), L"Categories");
        EmbeddedUiaTest::Bridge bridge(test.view, 320, 160);
        Hr(bridge.Attach(), "attach the row-focus tree");
        UiaTest::Subscription subscription;
        subscription.focus = true;
        EmbeddedClientWalk walk(bridge, std::move(subscription));
        test.view.Controls().SetFocusControl(tree);
        PublishEmbeddedView(test, bridge, "publish tree focus");
        walk.Expect(walk.client.WaitForEvent(heardFocus(UIA_TreeItemControlTypeId, L"Général")), "gaining tree focus announces the focused item");
        tree->SetFocusedItemId(2u);
        PublishEmbeddedView(test, bridge, "publish a focus-only move within the selected tree items");
        walk.Expect(walk.client.WaitForEvent(heardFocus(UIA_TreeItemControlTypeId, L"Volets")), "a focus-only tree move announces its item");
        Check(tree->GetSelectedItemIds().size() == 2u, "focus events do not change the multi-selection");
    }
    {
        EmbeddedNumberedGridModel model;
        auto control = std::make_unique<DxUi::Grid>();
        auto* grid   = control.get();
        grid->SetModel(&model);
        Check(grid->RequestSelectRow(2u, 0u), "select the initial grid row");
        EmbeddedSingleControlView test(gpu, std::move(control), L"Results");
        EmbeddedUiaTest::Bridge bridge(test.view, 320, 160);
        Hr(bridge.Attach(), "attach the row-focus grid");
        UiaTest::Subscription subscription;
        subscription.focus = true;
        EmbeddedClientWalk walk(bridge, std::move(subscription));
        test.view.Controls().SetFocusControl(grid);
        PublishEmbeddedView(test, bridge, "publish grid focus");
        walk.Expect(walk.client.WaitForEvent(heardFocus(UIA_DataItemControlTypeId, L"Ligne 3")), "gaining grid focus announces the focused row");
        Check(grid->RequestSelectRow(1u, MK_SHIFT), "extend a grid range upward");
        PublishEmbeddedView(test, bridge, "publish the moving grid range endpoint");
        walk.Expect(walk.client.WaitForEvent(heardFocus(UIA_DataItemControlTypeId, L"Ligne 2")), "a grid range announces its moving endpoint");
        walk.client.Settle();
        Hr(bridge.Update(false), "the application loses keyboard focus");
        walk.client.Settle();
        const auto rowFocusCount = [&]
        {
            return std::ranges::count_if(walk.client.Events(), [](const UiaTest::HeardEvent& event) {
                return event.kind == UiaTest::EventKind::Focus && event.controlType == UIA_DataItemControlTypeId && event.name.starts_with(L"Ligne ");
            });
        };
        const auto eventsBefore = rowFocusCount();
        Check(grid->RequestSelectRow(0u, 0u), "change a background grid row");
        PublishEmbeddedView(test, bridge, "publish the background row");
        walk.client.Settle();
        walk.Expect(rowFocusCount() == eventsBefore, "a view without application keyboard focus raises no row focus event");
        Hr(bridge.Update(true), "the application regains keyboard focus");
        walk.Expect(walk.client.WaitForEvent(heardFocus(UIA_DataItemControlTypeId, L"Ligne 1")), "regaining focus announces the current grid row");
    }
}

__declspec(noinline) static void TestEmbeddedRangeMetadataChangesWakeAndReachSubscribedClient(GraphicsFixture& gpu)
{
    auto control = std::make_unique<DxUi::Slider>();
    auto* slider = control.get();
    slider->SetValue(42.0);
    EmbeddedSingleControlView test(gpu, std::move(control), L"Opacity");
    EmbeddedUiaTest::Bridge bridge(test.view, 320, 160);
    Hr(bridge.Attach(), "attach the range-metadata slider");
    UiaTest::Subscription subscription;
    subscription.properties = {UIA_RangeValueValuePropertyId,
                               UIA_RangeValueMinimumPropertyId,
                               UIA_RangeValueMaximumPropertyId,
                               UIA_RangeValueSmallChangePropertyId,
                               UIA_RangeValueLargeChangePropertyId};
    EmbeddedClientWalk walk(bridge, std::move(subscription));
    const auto publish = [&]
    {
        Check(test.view.Prepare(320, 160, 96) == S_OK, "a range setter requests changed preparation without an explicit invalidation");
        Hr(bridge.Update(), "publish the changed range metadata");
    };
    const auto expect = [&](PROPERTYID property, double value)
    {
        walk.Expect(walk.client.WaitForEvent(EmbeddedHeardProperty(property, UIA_SliderControlTypeId, L"Opacity", std::to_wstring(value))),
                    "an application-window subscriber receives the embedded range property change");
    };
    slider->SetMinimum(44.0);
    publish();
    expect(UIA_RangeValueValuePropertyId, 44.0);
    expect(UIA_RangeValueMinimumPropertyId, 44.0);
    slider->SetMaximum(45.0);
    publish();
    expect(UIA_RangeValueMaximumPropertyId, 45.0);
    slider->SetStep(12.0);
    publish();
    expect(UIA_RangeValueSmallChangePropertyId, 12.0);
    expect(UIA_RangeValueLargeChangePropertyId, 12.0);
    slider->SetLargeStep(15.0);
    publish();
    expect(UIA_RangeValueLargeChangePropertyId, 15.0);
}

#if DXUI_ENABLE_DIAGNOSTICS
// A tree model whose next count query runs the application callback a test armed. Every whole accessibility build reads the
// count of a tree's rows, so the callback runs inside the publication of an UpdateAccessibility.
class EmbeddedCallbackTreeModel final : public DxUi::ITreeModel
{
public:
    mutable std::function<void()> onCount; // One shot.

    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        if (onCount)
            std::exchange(onCount, nullptr)();
        return 3u;
    }

    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
    {
        item.id   = visibleIndex + 1u;
        item.text = L"Row " + std::to_wstring(visibleIndex + 1u);
    }
};

class EmbeddedNullSite final : public DxUi::EmbeddedAccessibilitySite
{
public:
    HRESULT Navigate(NavigateDirection, IRawElementProviderFragment** result) noexcept override
    {
        *result = nullptr;
        return S_OK;
    }
    HRESULT FragmentRoot(IRawElementProviderFragmentRoot** result) noexcept override
    {
        *result = nullptr;
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    HRESULT RequestFocus() noexcept override
    {
        return S_OK;
    }
};

// A view whose root panel holds a tree of EmbeddedCallbackTreeModel, published whole while a client is taken to listen, so
// every changed update builds and reads the model.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
struct EmbeddedCallbackTreeView final
{
    explicit EmbeddedCallbackTreeView(GraphicsFixture& gpu)
    {
        DxUi::DebugSetAccessibilitySystemListenersForTest(true);
        DxUi::DebugSetAccessibilityWholePublicationForTest(true);
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), pool), "pool for the callback tree view");
        Hr(view.Attach(pool, StoppedTestClock()), "callback tree view");
        auto root = std::make_unique<DxUi::Panel>();
        tree      = root->AddChild<DxUi::Tree>();
        tree->SetBounds(D2D1::RectF(0, 0, 240, 96));
        tree->SetModel(&model);
        tree->SetAccessibleName(L"Callback tree");
        view.Controls().SetRoot(std::move(root));
        Hr(view.Prepare(320, 160, 96), "prepare the callback tree view");
    }
    ~EmbeddedCallbackTreeView()
    {
        model.onCount = nullptr;
        view.DisconnectAccessibility();
        view.Detach();
        DxUi::DebugSetAccessibilityWholePublicationForTest(false);
        DxUi::DebugSetAccessibilitySystemListenersForTest(outerListeners);
    }

    [[nodiscard]] HRESULT Attach(uint64_t runtimeId, const DxUi::EmbeddedAccessibilityPlacement& placement) noexcept
    {
        return view.AttachAccessibility(site, runtimeId, placement);
    }
    [[nodiscard]] bool HasProvider()
    {
        wil::com_ptr_nothrow<IRawElementProviderFragmentRoot> provider;
        return view.GetAccessibilityProvider(provider.put()) == S_OK && provider;
    }

    const std::optional<bool> outerListeners = DxUi::DebugGetAccessibilitySystemListenersForTest();
    std::shared_ptr<DxUi::GraphicsDevice> pool;
    std::shared_ptr<EmbeddedNullSite> site = std::make_shared<EmbeddedNullSite>();
    EmbeddedCallbackTreeModel model;
    DxUi::Tree* tree = nullptr;
    DxUi::EmbeddedHost view;
};
#pragma warning(pop)

constexpr DxUi::EmbeddedAccessibilityPlacement kEmbeddedCallbackPlacement{{0.0, 0.0, 320.0, 160.0}, true};
constexpr DxUi::EmbeddedAccessibilityPlacement kEmbeddedCallbackUnfocused{{0.0, 0.0, 320.0, 160.0}, false};

// A model callback disconnects the view while an update publishes. No provider holds the attachment, so the disconnect releases
// its last outside reference: the update keeps its own, writes nothing to the detached target and reports that nothing was
// published. Attached again with the same placement, the view publishes.
__declspec(noinline) static void TestEmbeddedUpdateDisconnectedByAModelCallback(GraphicsFixture& gpu)
{
    EmbeddedCallbackTreeView test(gpu);
    Hr(test.Attach(0x5E4D6001ull, kEmbeddedCallbackPlacement), "attach the callback tree view");
    test.model.onCount  = [&] { test.view.DisconnectAccessibility(); };
    const HRESULT moved = test.view.UpdateAccessibility(kEmbeddedCallbackUnfocused);
    std::cerr << "    [W8.2] update disconnected by a model callback: 0x" << std::hex << static_cast<uint32_t>(moved) << std::dec << '\n';
    Check(! test.model.onCount, "the update's publication reads the model");
    Check(moved == S_FALSE, "an update whose attachment a model callback disconnected publishes nothing and says so");
    Check(! test.HasProvider(), "the disconnected view has no provider");
    Check(test.Attach(0x5E4D6002ull, kEmbeddedCallbackUnfocused) == S_OK && test.HasProvider(), "attached again at the same placement, the view publishes");
}

// A model callback replaces the view's root while an update publishes: the build is superseded and nothing is published. The
// attachment belonged to the old root, so it publishes no more; attached again with the same placement, the view publishes
// the new root.
__declspec(noinline) static void TestEmbeddedUpdateSupersededByARootReplacement(GraphicsFixture& gpu)
{
    EmbeddedCallbackTreeView test(gpu);
    Hr(test.Attach(0x5E4D6003ull, kEmbeddedCallbackPlacement), "attach the callback tree view");
    Check(test.HasProvider(), "the attached view has a provider");
    test.model.onCount = [&]
    {
        auto replacement = std::make_unique<DxUi::Panel>();
        replacement->AddChild<DxUi::Label>(L"Replacement")->SetBounds(D2D1::RectF(0, 0, 200, 24));
        test.view.Controls().SetRoot(std::move(replacement));
        test.tree = nullptr;
    };
    const HRESULT superseded = test.view.UpdateAccessibility(kEmbeddedCallbackUnfocused);
    std::cerr << "    [W8.2] update superseded by a root replacement: 0x" << std::hex << static_cast<uint32_t>(superseded) << std::dec << '\n';
    Check(! test.model.onCount, "the update's publication reads the model");
    Check(superseded == S_FALSE, "an update a model callback superseded publishes nothing and says so");
    Hr(test.view.Prepare(320, 160, 96), "prepare the replacement root");
    Check(test.view.UpdateAccessibility(kEmbeddedCallbackUnfocused) == S_FALSE, "the old root's attachment publishes no more");
    test.view.DisconnectAccessibility();
    Check(test.Attach(0x5E4D6004ull, kEmbeddedCallbackUnfocused) == S_OK && test.HasProvider(), "attached again at the same placement, the view publishes");
}

// A model callback disconnects and attaches the view again while an update publishes: the update reports that it published
// nothing and leaves the new attachment as that attachment made it, with its own placement and preparation.
__declspec(noinline) static void TestEmbeddedUpdateReattachedByAModelCallback(GraphicsFixture& gpu)
{
    EmbeddedCallbackTreeView test(gpu);
    Hr(test.Attach(0x5E4D6005ull, kEmbeddedCallbackPlacement), "attach the callback tree view");
    HRESULT nested     = E_FAIL;
    test.model.onCount = [&]
    {
        test.view.DisconnectAccessibility();
        nested = test.Attach(0x5E4D6006ull, kEmbeddedCallbackPlacement);
    };
    const HRESULT moved = test.view.UpdateAccessibility(kEmbeddedCallbackUnfocused);
    std::cerr << "    [W8.2] update reattached by a model callback: 0x" << std::hex << static_cast<uint32_t>(moved) << ", nested attach 0x"
              << static_cast<uint32_t>(nested) << std::dec << '\n';
    Check(nested == S_OK, "the callback's attachment publishes");
    Check(moved == S_FALSE, "the update whose attachment was replaced publishes nothing and says so");
    Check(test.HasProvider(), "the callback's attachment stays");
    Check(test.view.UpdateAccessibility(kEmbeddedCallbackPlacement) == S_FALSE, "the new attachment keeps its own placement and preparation");
    Check(test.view.UpdateAccessibility(kEmbeddedCallbackUnfocused) == S_OK, "the new attachment publishes the next change");
}

// A model callback disconnects and attaches the view again during attach's first update. The first attachment published
// nothing and says so, and its failure disconnects only itself: the callback's attachment survives.
__declspec(noinline) static void TestEmbeddedAttachReplacedByAModelCallback(GraphicsFixture& gpu)
{
    EmbeddedCallbackTreeView test(gpu);
    HRESULT nested     = E_FAIL;
    test.model.onCount = [&]
    {
        test.view.DisconnectAccessibility();
        nested = test.Attach(0x5E4D6008ull, kEmbeddedCallbackPlacement);
    };
    const HRESULT attached = test.Attach(0x5E4D6007ull, kEmbeddedCallbackPlacement);
    std::cerr << "    [W8.2] attach replaced by a model callback: 0x" << std::hex << static_cast<uint32_t>(attached) << ", nested attach 0x"
              << static_cast<uint32_t>(nested) << std::dec << '\n';
    Check(nested == S_OK, "the callback's attachment publishes");
    Check(attached == S_FALSE, "the replaced attachment published nothing and says so");
    Check(test.HasProvider(), "the callback's attachment survives the replaced attachment's failure");
    Check(test.view.UpdateAccessibility(kEmbeddedCallbackPlacement) == S_FALSE, "the surviving attachment keeps its own placement and preparation");
}

__declspec(noinline) static void TestEmbeddedUpdateRefusesSameTargetPublicationDuringAModelCallback(GraphicsFixture& gpu)
{
    EmbeddedCallbackTreeView test(gpu);
    Hr(test.Attach(0x5E4D6009ull, kEmbeddedCallbackPlacement), "attach a tree for the recursive update");
    constexpr DxUi::EmbeddedAccessibilityPlacement moved{{40.0, 56.0, 320.0, 160.0}, true};
    HRESULT nested              = E_FAIL;
    test.model.onCount          = [&] { nested = test.view.UpdateAccessibility(moved); };
    const uint64_t publications = DxUi::DebugGetAccessibilityPublicationCountForTest();
    const HRESULT outer         = test.view.UpdateAccessibility(kEmbeddedCallbackUnfocused);
    Check(nested == S_FALSE, "a model callback cannot publish recursively on the same target");
    Check(outer == S_OK && DxUi::DebugGetAccessibilityPublicationCountForTest() == publications + 1u, "the outer update publishes exactly once");
    Check(test.view.UpdateAccessibility(kEmbeddedCallbackUnfocused) == S_FALSE, "the outer placement is current");
    Check(test.view.UpdateAccessibility(moved) == S_OK, "a later independent update can publish the other placement");
}
#endif

__declspec(noinline) static void TestEmbeddedScrolledControlsAndPasswordRevealRaiseBoundsAndOffscreen(GraphicsFixture& gpu)
{
    auto root    = std::make_unique<DxUi::Panel>();
    auto* scroll = root->AddChild<DxUi::ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(8.0f, 8.0f, 248.0f, 88.0f));
    scroll->SetContentHeight(260.0f);
    auto* field = scroll->AddChild<DxUi::TextField>(L"pass-word");
    field->SetAccessibleName(L"SecretBox");
    field->SetMasked(true);
    field->SetPasswordRevealMode(DxUi::PasswordRevealMode::Peek);
    field->SetBounds(D2D1::RectF(12.0f, 12.0f, 200.0f, 44.0f));

    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "embedded scrolled UIA graphics");
    DxUi::EmbeddedHost view;
    Hr(view.Attach(std::move(graphics), StoppedTestClock()), "attach embedded scrolled UIA host");
    view.Controls().SetRoot(std::move(root));
    view.Controls().SetFocusControl(field, false);
    Hr(view.Prepare(320, 160, 96.0f), "prepare embedded scrolled UIA host");

    EmbeddedUiaTest::Bridge bridge(view, 320, 160);
    Hr(bridge.Attach(true, 0x5343'524F'4C4C'0002ull), "attach embedded scrolled UIA bridge");
    UiaTest::Subscription subscription;
    subscription.properties = {UIA_BoundingRectanglePropertyId, UIA_IsOffscreenPropertyId};
    EmbeddedClientWalk walk(bridge, std::move(subscription));

    // Scroll field + reveal button offscreen (below top clip) and verify events reach the subscribed client.
    scroll->SetScrollOffset(120.0f);
    Hr(view.Prepare(320, 160, 96.0f), "prepare after embedded scroll offscreen");
    Hr(bridge.Update(true), "publish after embedded scroll offscreen");
    walk.Expect(walk.client.WaitForEvent(
                    [](const UiaTest::HeardEvent& event)
    {
        return event.kind == UiaTest::EventKind::Property && event.id == UIA_IsOffscreenPropertyId && event.controlType == UIA_EditControlTypeId &&
               event.name == L"SecretBox";
    }),
                "subscribed client receives IsOffscreen change for scrolled control");
    walk.Expect(walk.client.WaitForEvent([](const UiaTest::HeardEvent& event)
    { return event.kind == UiaTest::EventKind::Property && event.id == UIA_IsOffscreenPropertyId && event.controlType == UIA_ButtonControlTypeId; }),
                "subscribed client receives IsOffscreen change for scrolled password reveal button");
    walk.Expect(walk.client.WaitForEvent(
                    [](const UiaTest::HeardEvent& event)
    {
        return event.kind == UiaTest::EventKind::Property && event.id == UIA_BoundingRectanglePropertyId && event.controlType == UIA_EditControlTypeId &&
               event.name == L"SecretBox";
    }),
                "subscribed client receives BoundingRectangle change for scrolled control");
}

__declspec(noinline) static void TestEmbeddedUiaEventHarness(GraphicsFixture& gpu)
{
#if DXUI_ENABLE_DIAGNOSTICS
    TestEmbeddedUpdateDisconnectedByAModelCallback(gpu);
    TestEmbeddedUpdateSupersededByARootReplacement(gpu);
    TestEmbeddedUpdateReattachedByAModelCallback(gpu);
    TestEmbeddedAttachReplacedByAModelCallback(gpu);
    TestEmbeddedUpdateRefusesSameTargetPublicationDuringAModelCallback(gpu);
#endif
    TestEmbeddedSingleTreeIsNavigableFromTheApplicationsElement(gpu);
    TestEmbeddedSingleGridIsNavigableFromTheApplicationsElement(gpu);
    TestEmbeddedSingleTreeEventsReachAClientSubscribedToTheApplicationsWindow(gpu);
#if DXUI_ENABLE_DIAGNOSTICS
    TestEmbeddedTreeBadgeStatusNotificationsArePerItemCoalescedAndPruned(gpu);
    TestEmbeddedPropertyRegistrationRejectsRetiredControl(gpu);
#endif
    TestEmbeddedSingleGridEventsReachAClientSubscribedToTheApplicationsWindow(gpu);
    TestEmbeddedMultiSelectTreeRaisesItsSelectionEventsToAClientOfTheApplicationsWindow(gpu);
    TestEmbeddedSelectionEventsEndWhenTheViewLeavesWhileTheyAreRaised(gpu);
    TestEmbeddedRowFocusChangesReachSubscribedClient(gpu);
    TestEmbeddedRangeMetadataChangesWakeAndReachSubscribedClient(gpu);
    TestEmbeddedScrolledControlsAndPasswordRevealRaiseBoundsAndOffscreen(gpu);
}
