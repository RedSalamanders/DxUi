// The duty to invalidate on a window host (plan item W4.9): see Controls.Tests.InvalidationDuty.h.
#include "Controls.Tests.InvalidationDuty.h"

#include "Controls.Tests.RegionFrameProbe.h"
#include "Embedded.Tests.PerformanceGridModels.h"

#include <array>
#include <format>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
namespace
{
using namespace RegionFrameProbe;

constexpr std::array<DxUi::WindowHost::PresentationMode, 2u> kModes{DxUi::WindowHost::PresentationMode::HwndSwapChain,
                                                                    DxUi::WindowHost::PresentationMode::CompositionSwapChain};

[[nodiscard]] const char* ModeName(DxUi::WindowHost::PresentationMode mode) noexcept
{
    return mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain ? "composition" : "hwnd";
}

// One named change of a scene.
struct Change final
{
    std::string name;
    std::function<void()> apply;
};

// Each change, the frames it asked for, then the marker's region frame elsewhere; failures name the change and what differs.
void RunChanges(AttachedHostWindow& window,
                const Marker& marker,
                bool composition,
                const char* scene,
                const std::vector<Change>& changes,
                std::vector<std::string>& failures)
{
    for (const Change& change : changes)
    {
        const StepResult result = ChangeThenRegionFrameElsewhere(window, marker, composition, change.apply);
        std::cout << std::format("    [W4.9] {} {}: {} present(s) for the change ({} partial, {} px), marker frame {} partial; {}\n",
                                 scene,
                                 change.name,
                                 result.changePresents,
                                 result.changePresentsPartial,
                                 result.changePixels,
                                 result.markerPresentsPartial,
                                 result.mismatch.empty() ? "presented image current" : result.mismatch);
        if (result.markerPresentsPartial != 1u)
            failures.push_back(std::format("{} {}: the marker's frame was not one region frame", scene, change.name));
        if (! result.mismatch.empty())
            failures.push_back(std::format("{} {}: after a region frame elsewhere, {}", scene, change.name, result.mismatch));
    }
}

void ReportFailures(const std::vector<std::string>& failures, const char* what)
{
    for (const std::string& failure : failures)
        std::cerr << "    [W4.9] FAIL " << failure << '\n';
    Require(failures.empty(), what);
}

constexpr SIZE kClientPx{360, 240};
// The marker lies in a strip right of the control under test, so its region frame repaints none of it.
constexpr D2D1_RECT_F kControlDip{0.0f, 0.0f, 280.0f, 240.0f};
constexpr D2D1_RECT_F kMarkerDip{320.0f, 200.0f, 330.0f, 210.0f};

[[nodiscard]] std::vector<DxUi::TreeItemData> TreeItems()
{
    std::vector<DxUi::TreeItemData> items;
    for (uint64_t id = 1u; id <= 400u; ++id)
    {
        DxUi::TreeItemData item;
        item.id          = id;
        item.text        = std::format(L"Item {} of the tree", id);
        item.depth       = static_cast<uint32_t>(id % 3u);
        item.hasChildren = id % 3u == 0u;
        items.push_back(std::move(item));
    }
    return items;
}

// A delegate that applies an expansion to the model and publishes it, as an application's does (the tree asks it to).
class ExpandingTreeDelegate final : public DxUi::ITreeDelegate
{
public:
    ExpandingTreeDelegate(MutableTreeModel& model, std::vector<DxUi::TreeItemData>& items) noexcept : _model(&model), _items(&items)
    {
    }
    DxUi::Tree* tree = nullptr;
    void OnTreeToggleExpanded(uint64_t itemId, bool expanded) override
    {
        for (DxUi::TreeItemData& item : *_items)
            if (item.id == itemId)
                item.expanded = expanded;
        _model->SetVisibleItems(*_items);
        if (tree)
            tree->NotifyDataChanged();
    }

private:
    MutableTreeModel* _model;
    std::vector<DxUi::TreeItemData>* _items;
};

// The test program's own UI Automation client calls: the window's provider, an element found by name (depth first), and a
// pattern of it. The calls run on the window's thread, where the provider acts at once.
[[nodiscard]] wil::com_ptr_nothrow<IRawElementProviderFragment> WindowRoot(HWND hwnd)
{
    wil::com_ptr_nothrow<IRawElementProviderFragmentRoot> root;
    root.attach(DxUi::CreateWindowHostAccessibilityProvider(hwnd));
    Require(root != nullptr, "the window answers UI Automation");
    wil::com_ptr_nothrow<IRawElementProviderFragment> fragment;
    RequireSucceeded(root.query_to(fragment.put()), "the window's root is a fragment");
    return fragment;
}

[[nodiscard]] std::wstring NameOf(IRawElementProviderFragment& element)
{
    wil::com_ptr_nothrow<IRawElementProviderSimple> simple;
    if (FAILED(element.QueryInterface(IID_PPV_ARGS(simple.put()))))
        return {};
    VARIANT name{};
    VariantInit(&name);
    const HRESULT hr = simple->GetPropertyValue(UIA_NamePropertyId, &name);
    const auto clear = wil::scope_exit([&]() noexcept { VariantClear(&name); });
    return SUCCEEDED(hr) && name.vt == VT_BSTR ? std::wstring(name.bstrVal, SysStringLen(name.bstrVal)) : std::wstring{};
}

[[nodiscard]] wil::com_ptr_nothrow<IRawElementProviderFragment> FindByName(IRawElementProviderFragment& from, std::wstring_view name, int depth = 0)
{
    if (NameOf(from) == name)
    {
        wil::com_ptr_nothrow<IRawElementProviderFragment> self;
        self = &from;
        return self;
    }
    if (depth > 6)
        return {};
    wil::com_ptr_nothrow<IRawElementProviderFragment> child;
    static_cast<void>(from.Navigate(NavigateDirection_FirstChild, child.put()));
    for (int guard = 0; child && guard < 512; ++guard)
    {
        if (auto found = FindByName(*child.get(), name, depth + 1))
            return found;
        wil::com_ptr_nothrow<IRawElementProviderFragment> next;
        static_cast<void>(child->Navigate(NavigateDirection_NextSibling, next.put()));
        child = std::move(next);
    }
    return {};
}

template <typename Pattern> [[nodiscard]] wil::com_ptr_nothrow<Pattern> PatternOf(IRawElementProviderFragment& element, PATTERNID id)
{
    wil::com_ptr_nothrow<IRawElementProviderSimple> simple;
    RequireSucceeded(element.QueryInterface(IID_PPV_ARGS(simple.put())), "the element exposes its patterns");
    wil::com_ptr_nothrow<IUnknown> unknown;
    RequireSucceeded(simple->GetPatternProvider(id, unknown.put()), "the element answers the pattern");
    Require(unknown != nullptr, "the element supports the pattern");
    wil::com_ptr_nothrow<Pattern> pattern;
    RequireSucceeded(unknown.query_to(pattern.put()), "the pattern has its interface");
    return pattern;
}

// Each change, the frames it asked for, and the presented image read at once (a change that asks for no frame shows nothing
// until something else repaints); then the marker's region frame elsewhere and the presented image again.
void RunChangesSeenAtOnce(AttachedHostWindow& window,
                          const Marker& marker,
                          bool composition,
                          const char* scene,
                          const std::vector<Change>& changes,
                          std::vector<std::string>& failures)
{
    for (const Change& change : changes)
    {
        uint64_t presents = 0u;
        {
            const DxUi::Detail::WorkCounterScope scope;
            change.apply();
            PumpFrames(window);
            presents = scope.Delta().frame.presents;
        }
        const std::string atOnce = PresentedAgainstWholeDraw(window, composition);
        std::cout << std::format(
            "    [W4.9] {} {}: {} present(s) for the change; {}\n", scene, change.name, presents, atOnce.empty() ? "presented image current" : atOnce);
        if (! atOnce.empty())
            failures.push_back(std::format("{} {}: after the frames the change asked for, {}", scene, change.name, atOnce));
        PumpFrames(window); // what the whole draw above may have asked for
        RunChanges(window, marker, composition, scene, {Change{change.name + " (then a region frame)", [] {}}}, failures);
    }
}

// The element named `name` under the window's root, which must exist.
[[nodiscard]] wil::com_ptr_nothrow<IRawElementProviderFragment> Element(HWND hwnd, std::wstring_view name)
{
    const auto root = WindowRoot(hwnd);
    auto found      = FindByName(*root.get(), name);
    Require(found != nullptr, "the UI Automation element is found by its name");
    return found;
}
} // namespace
#pragma warning(pop)

void TestInvalidationDutyTreeProgrammaticChangesReachThePresentedImage()
{
    std::vector<std::string> failures;
    const bool ran = RunOnProbeThread([&]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the tree window is per-monitor DPI aware");
        for (const auto mode : kModes)
        {
            const bool composition = mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain;
            // Declared before the window: the tree refers to them until the window's host is gone.
            std::vector<DxUi::TreeItemData> items = TreeItems();
            MutableTreeModel model;
            model.SetVisibleItems(items);
            ExpandingTreeDelegate expander(model, items);
            AttachedHostWindow window(mode, true);
            DxUi::WindowHost& host = window.Host();
            auto theme             = host.GetTheme();
            theme.reducedMotion    = true;
            host.SetTheme(theme);
            auto root    = std::make_unique<DxUi::Panel>();
            auto* tree   = root->AddChild<DxUi::Tree>();
            auto* marker = root->AddChild<Marker>();
            tree->SetModel(&model);
            tree->SetDelegate(&expander);
            expander.tree = tree;
            PlaceAt96Dpi(window, kClientPx);
            root->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 240.0f));
            tree->SetBounds(kControlDip);
            marker->SetBounds(kMarkerDip);
            host.SetRoot(std::move(root));
            window.PumpMessages();
            PumpFrames(window);
            const std::string scene = std::format("tree {}", ModeName(mode));
            std::vector<Change> changes;
            for (const size_t index : {6u, 7u, 30u, 2u})
                changes.push_back({std::format("RequestSelectVisibleItem({})", index),
                                   [tree, index] { Require(tree->RequestSelectVisibleItem(index), "the tree selects"); }});
            changes.push_back({"SetSelectedItemId(5)", [tree] { tree->SetSelectedItemId(5u); }});
            changes.push_back({"SetFocusedItemId(9)", [tree] { tree->SetFocusedItemId(9u); }});
            changes.push_back({"RequestFocusVisibleItem(40)", [tree] { Require(tree->RequestFocusVisibleItem(40u), "the tree focuses"); }});
            changes.push_back({"SetMultiSelectEnabled(true)", [tree] { tree->SetMultiSelectEnabled(true); }});
            changes.push_back(
                {"RequestAddVisibleItemToSelection(3)", [tree] { Require(tree->RequestAddVisibleItemToSelection(3u), "the tree adds to its selection"); }});
            changes.push_back(
                {"RequestAddVisibleItemToSelection(4)", [tree] { Require(tree->RequestAddVisibleItemToSelection(4u), "the tree adds to its selection"); }});
            changes.push_back({"RequestRemoveVisibleItemFromSelection(3)",
                               [tree] { Require(tree->RequestRemoveVisibleItemFromSelection(3u), "the tree removes from its selection"); }});
            changes.push_back({"SetSelectedItemIds(1,2)",
                               [tree]
            {
                const std::array<uint64_t, 2u> ids{1u, 2u};
                tree->SetSelectedItemIds(ids);
            }});
            changes.push_back({"RequestExpandedState(2, true)", [tree] { Require(tree->RequestExpandedState(2u, true), "the tree expands"); }});
            changes.push_back({"RequestExpandedState(2, false)", [tree] { Require(tree->RequestExpandedState(2u, false), "the tree collapses"); }});
            RunChanges(window, *marker, composition, scene.c_str(), changes, failures);
        }
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    ReportFailures(failures, "W4.9: every programmatic Tree change reaches the presented image without a whole frame");
}

void TestInvalidationDutyGridProgrammaticChangesReachThePresentedImage()
{
    std::vector<std::string> failures;
    const bool ran = RunOnProbeThread([&]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the grid window is per-monitor DPI aware");
        for (const auto mode : kModes)
        {
            const bool composition = mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain;
            LargeGridModel model(2048u, 6u, 72.0f); // before the window: the grid refers to it until its host is gone
            AttachedHostWindow window(mode, true);
            DxUi::WindowHost& host = window.Host();
            auto theme             = host.GetTheme();
            theme.reducedMotion    = true;
            host.SetTheme(theme);
            auto root    = std::make_unique<DxUi::Panel>();
            auto* grid   = root->AddChild<DxUi::Grid>();
            auto* marker = root->AddChild<Marker>();
            grid->SetRowHeightDip(24.0f);
            grid->SetHeaderHeightDip(28.0f);
            grid->SetModel(&model);
            PlaceAt96Dpi(window, kClientPx);
            root->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 240.0f));
            grid->SetBounds(kControlDip);
            marker->SetBounds(kMarkerDip);
            host.SetRoot(std::move(root));
            window.PumpMessages();
            PumpFrames(window);
            const std::string scene = std::format("grid {}", ModeName(mode));
            std::vector<Change> changes;
            for (const size_t row : {2u, 5u, 3u})
                changes.push_back({std::format("RequestSelectRow({})", row), [grid, row] { Require(grid->RequestSelectRow(row, 0u), "the grid selects"); }});
            changes.push_back({"SetFocusedRowId(row 1)", [grid] { grid->SetFocusedRowId(uint64_t{1u}); }});
            changes.push_back({"RequestFocusRow(4)", [grid] { Require(grid->RequestFocusRow(4u), "the grid focuses a row"); }});
            changes.push_back({"RequestFocusCell(6, 2)", [grid] { Require(grid->RequestFocusCell(6u, 2u), "the grid focuses a cell"); }});
            changes.push_back({"SetSelectionMode(Extended)", [grid] { grid->SetSelectionMode(DxUi::GridSelectionMode::Extended); }});
            changes.push_back({"RequestAddRowSelection(7)", [grid] { Require(grid->RequestAddRowSelection(7u), "the grid adds a row"); }});
            changes.push_back({"RequestAddRowSelection(8)", [grid] { Require(grid->RequestAddRowSelection(8u), "the grid adds a row"); }});
            changes.push_back({"RequestRemoveRowSelection(7)", [grid] { Require(grid->RequestRemoveRowSelection(7u), "the grid removes a row"); }});
            changes.push_back({"SetSelectedRowIds(rows 0, 1)",
                               [grid]
            {
                const std::array<uint64_t, 2u> ids{0u, 1u};
                grid->SetSelectedRowIds(ids);
            }});
            changes.push_back({"SetSelectionMode(Single)", [grid] { grid->SetSelectionMode(DxUi::GridSelectionMode::Single); }});
            changes.push_back({"EnsureRowVisible(500)", [grid] { grid->EnsureRowVisible(500u); }});
            changes.push_back({"EnsureRowVisible(0)", [grid] { grid->EnsureRowVisible(0u); }});
            changes.push_back({"ApplyColumnLayout (widths)",
                               [grid]
            {
                std::vector<DxUi::GridColumnLayoutEntry> layout = grid->CaptureColumnLayout();
                for (DxUi::GridColumnLayoutEntry& entry : layout)
                    entry.widthDip += 13.0f;
                grid->ApplyColumnLayout(layout);
            }});
            changes.push_back({"ApplyColumnLayout (order)",
                               [grid]
            {
                std::vector<DxUi::GridColumnLayoutEntry> layout = grid->CaptureColumnLayout();
                if (layout.size() >= 2u)
                    std::swap(layout[0].displayIndex, layout[1].displayIndex);
                grid->ApplyColumnLayout(layout);
            }});
            RunChanges(window, *marker, composition, scene.c_str(), changes, failures);
        }
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    ReportFailures(failures, "W4.9: every programmatic Grid change reaches the presented image without a whole frame");
}

void TestInvalidationDutyUiAutomationActionsReachThePresentedImage()
{
    std::vector<std::string> failures;
    const bool ran = RunOnProbeThread(
        [&]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the UI Automation window is per-monitor DPI aware");
        for (const auto mode : kModes)
        {
            const bool composition     = mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain;
            const std::string modeName = ModeName(mode);
            // A tree, and the simple controls with patterns, side by side; the marker below them.
            {
                // Declared before the window: the tree refers to them until the window's host is gone.
                std::vector<DxUi::TreeItemData> items = TreeItems();
                MutableTreeModel model;
                model.SetVisibleItems(items);
                ExpandingTreeDelegate expander(model, items);
                AttachedHostWindow window(mode, true);
                DxUi::WindowHost& host = window.Host();
                auto theme             = host.GetTheme();
                theme.reducedMotion    = true;
                host.SetTheme(theme);
                auto root    = std::make_unique<DxUi::Panel>();
                auto* tree   = root->AddChild<DxUi::Tree>();
                auto* button = root->AddChild<DxUi::Button>(L"Probe button");
                auto* check  = root->AddChild<DxUi::Checkbox>(L"Probe checkbox");
                auto* toggle = root->AddChild<DxUi::Toggle>(L"Probe toggle");
                auto* radio  = root->AddChild<DxUi::RadioButton>(L"Probe radio");
                auto* slider = root->AddChild<DxUi::Slider>();
                auto* field  = root->AddChild<DxUi::TextField>(L"Probe text");
                auto* tabs   = root->AddChild<DxUi::TabControl>();
                auto* marker = root->AddChild<Marker>();
                tree->SetModel(&model);
                tree->SetDelegate(&expander);
                expander.tree = tree;
                tree->SetAccessibleName(L"Probe tree");
                slider->SetAccessibleName(L"Probe slider");
                slider->SetMinimum(0.0);
                slider->SetMaximum(100.0);
                slider->SetValue(10.0);
                field->SetAccessibleName(L"Probe field");
                static_cast<void>(tabs->AddTab<DxUi::Panel>(L"First tab"));
                static_cast<void>(tabs->AddTab<DxUi::Panel>(L"Second tab"));
                PlaceAt96Dpi(window, SIZE{560, 320});
                root->SetBounds(D2D1::RectF(0.0f, 0.0f, 560.0f, 320.0f));
                tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 260.0f));
                button->SetBounds(D2D1::RectF(230.0f, 4.0f, 360.0f, 36.0f));
                check->SetBounds(D2D1::RectF(230.0f, 40.0f, 400.0f, 72.0f));
                toggle->SetBounds(D2D1::RectF(230.0f, 76.0f, 400.0f, 108.0f));
                radio->SetBounds(D2D1::RectF(230.0f, 112.0f, 400.0f, 144.0f));
                slider->SetBounds(D2D1::RectF(230.0f, 148.0f, 400.0f, 180.0f));
                field->SetBounds(D2D1::RectF(230.0f, 184.0f, 400.0f, 216.0f));
                tabs->SetBounds(D2D1::RectF(410.0f, 4.0f, 556.0f, 200.0f));
                marker->SetBounds(D2D1::RectF(540.0f, 300.0f, 550.0f, 310.0f));
                host.SetRoot(std::move(root));
                window.PumpMessages();
                PumpFrames(window);
                const HWND hwnd = window.Hwnd();
                std::vector<Change> changes;
                changes.push_back({"tree item Select",
                                   [hwnd]
                {
                    RequireSucceeded(PatternOf<ISelectionItemProvider>(*Element(hwnd, L"Item 4 of the tree").get(), UIA_SelectionItemPatternId)->Select(),
                                     "Select");
                }});
                changes.push_back({"tree item SetFocus", [hwnd] { RequireSucceeded(Element(hwnd, L"Item 7 of the tree")->SetFocus(), "SetFocus"); }});
                changes.push_back({"tree item Expand",
                                   [hwnd]
                {
                    RequireSucceeded(PatternOf<IExpandCollapseProvider>(*Element(hwnd, L"Item 3 of the tree").get(), UIA_ExpandCollapsePatternId)->Expand(),
                                     "Expand");
                }});
                changes.push_back({"tree item Collapse",
                                   [hwnd]
                {
                    RequireSucceeded(PatternOf<IExpandCollapseProvider>(*Element(hwnd, L"Item 3 of the tree").get(), UIA_ExpandCollapsePatternId)->Collapse(),
                                     "Collapse");
                }});
                changes.push_back({"tree multiple selection on", [tree] { tree->SetMultiSelectEnabled(true); }});
                changes.push_back({"tree item AddToSelection",
                                   [hwnd]
                {
                    RequireSucceeded(
                        PatternOf<ISelectionItemProvider>(*Element(hwnd, L"Item 5 of the tree").get(), UIA_SelectionItemPatternId)->AddToSelection(),
                        "AddToSelection");
                }});
                changes.push_back({"tree item RemoveFromSelection",
                                   [hwnd]
                {
                    RequireSucceeded(
                        PatternOf<ISelectionItemProvider>(*Element(hwnd, L"Item 5 of the tree").get(), UIA_SelectionItemPatternId)->RemoveFromSelection(),
                        "RemoveFromSelection");
                }});
                changes.push_back({"button Invoke",
                                   [hwnd]
                { RequireSucceeded(PatternOf<IInvokeProvider>(*Element(hwnd, L"Probe button").get(), UIA_InvokePatternId)->Invoke(), "Invoke"); }});
                changes.push_back({"checkbox Toggle",
                                   [hwnd]
                { RequireSucceeded(PatternOf<IToggleProvider>(*Element(hwnd, L"Probe checkbox").get(), UIA_TogglePatternId)->Toggle(), "Toggle"); }});
                changes.push_back({"toggle Toggle",
                                   [hwnd]
                { RequireSucceeded(PatternOf<IToggleProvider>(*Element(hwnd, L"Probe toggle").get(), UIA_TogglePatternId)->Toggle(), "Toggle"); }});
                changes.push_back({"radio Select",
                                   [hwnd]
                {
                    RequireSucceeded(PatternOf<ISelectionItemProvider>(*Element(hwnd, L"Probe radio").get(), UIA_SelectionItemPatternId)->Select(), "Select");
                }});
                changes.push_back({"slider RangeValue SetValue",
                                   [hwnd]
                {
                    RequireSucceeded(PatternOf<IRangeValueProvider>(*Element(hwnd, L"Probe slider").get(), UIA_RangeValuePatternId)->SetValue(70.0),
                                     "SetValue");
                }});
                changes.push_back({"text field Value SetValue",
                                   [hwnd]
                {
                    RequireSucceeded(
                        PatternOf<IValueProvider>(*Element(hwnd, L"Probe field").get(), UIA_ValuePatternId)->SetValue(L"Changed through UI Automation"),
                        "SetValue");
                }});
                changes.push_back({"text field SetFocus", [hwnd] { RequireSucceeded(Element(hwnd, L"Probe field")->SetFocus(), "SetFocus"); }});
                changes.push_back({"text field text range Select",
                                   [hwnd]
                {
                    const auto text = PatternOf<ITextProvider>(*Element(hwnd, L"Probe field").get(), UIA_TextPatternId);
                    wil::com_ptr_nothrow<ITextRangeProvider> range;
                    RequireSucceeded(text->get_DocumentRange(range.put()), "the document range");
                    RequireSucceeded(range->Select(), "the range selects");
                }});
                changes.push_back({"tab item Select",
                                   [hwnd]
                { RequireSucceeded(PatternOf<ISelectionItemProvider>(*Element(hwnd, L"Second tab").get(), UIA_SelectionItemPatternId)->Select(), "Select"); }});
                RunChanges(window, *marker, composition, (std::string("uia controls ") + modeName).c_str(), changes, failures);
            }
            // A grid.
            {
                LargeGridModel model(2048u, 6u, 72.0f); // before the window: the grid refers to it until its host is gone
                AttachedHostWindow window(mode, true);
                DxUi::WindowHost& host = window.Host();
                auto theme             = host.GetTheme();
                theme.reducedMotion    = true;
                host.SetTheme(theme);
                auto root    = std::make_unique<DxUi::Panel>();
                auto* grid   = root->AddChild<DxUi::Grid>();
                auto* marker = root->AddChild<Marker>();
                grid->SetRowHeightDip(24.0f);
                grid->SetHeaderHeightDip(28.0f);
                grid->SetSelectionMode(DxUi::GridSelectionMode::Extended);
                grid->SetAccessibleName(L"Probe grid");
                grid->SetModel(&model);
                PlaceAt96Dpi(window, kClientPx);
                root->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 240.0f));
                grid->SetBounds(kControlDip);
                marker->SetBounds(kMarkerDip);
                host.SetRoot(std::move(root));
                window.PumpMessages();
                PumpFrames(window);
                const HWND hwnd   = window.Hwnd();
                const auto cellAt = [hwnd](int row, int column)
                {
                    const auto gridElement = Element(hwnd, L"Probe grid");
                    const auto pattern     = PatternOf<IGridProvider>(*gridElement.get(), UIA_GridPatternId);
                    wil::com_ptr_nothrow<IRawElementProviderSimple> cell;
                    RequireSucceeded(pattern->GetItem(row, column, cell.put()), "the grid answers a cell");
                    wil::com_ptr_nothrow<IRawElementProviderFragment> fragment;
                    RequireSucceeded(cell.query_to(fragment.put()), "the cell is a fragment");
                    return fragment;
                };
                const auto rowOf = [cellAt](int row)
                {
                    const auto cell = cellAt(row, 0);
                    wil::com_ptr_nothrow<IRawElementProviderFragment> parent;
                    RequireSucceeded(cell->Navigate(NavigateDirection_Parent, parent.put()), "the cell's parent is its row");
                    return parent;
                };
                std::vector<Change> changes;
                changes.push_back({"grid row Select",
                                   [rowOf]
                { RequireSucceeded(PatternOf<ISelectionItemProvider>(*rowOf(3).get(), UIA_SelectionItemPatternId)->Select(), "Select"); }});
                changes.push_back({"grid row AddToSelection",
                                   [rowOf]
                { RequireSucceeded(PatternOf<ISelectionItemProvider>(*rowOf(5).get(), UIA_SelectionItemPatternId)->AddToSelection(), "AddToSelection"); }});
                changes.push_back({"grid row RemoveFromSelection",
                                   [rowOf]
                {
                    RequireSucceeded(PatternOf<ISelectionItemProvider>(*rowOf(5).get(), UIA_SelectionItemPatternId)->RemoveFromSelection(),
                                     "RemoveFromSelection");
                }});
                changes.push_back({"grid cell SetFocus", [cellAt] { RequireSucceeded(cellAt(6, 2)->SetFocus(), "SetFocus"); }});
                // A cell's or a row's element answers its patterns only while its row is realized (on screen), and the vertical
                // scroll stops at whole rows: a cell's ScrollIntoView changes the image through the horizontal scroll, here the
                // last of 6 columns of 72 DIP, outside the grid's 280 DIP; a row's ScrollIntoView of a realized row changes nothing.
                changes.push_back({"grid cell ScrollIntoView",
                                   [cellAt]
                { RequireSucceeded(PatternOf<IScrollItemProvider>(*cellAt(2, 5).get(), UIA_ScrollItemPatternId)->ScrollIntoView(), "ScrollIntoView"); }});
                changes.push_back({"grid row ScrollIntoView",
                                   [rowOf]
                { RequireSucceeded(PatternOf<IScrollItemProvider>(*rowOf(3).get(), UIA_ScrollItemPatternId)->ScrollIntoView(), "ScrollIntoView"); }});
                RunChanges(window, *marker, composition, (std::string("uia grid ") + modeName).c_str(), changes, failures);
            }
        }
    },
        true);
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    ReportFailures(failures, "W4.9: every UI Automation action that changes something visible reaches the presented image without a whole frame");
}

namespace
{
// A tokenizer that marks every "int" as a keyword: the fence below paints in two colours while it is set.
bool MarkInt(std::wstring_view, std::wstring_view text, std::vector<DxUi::RichText::CodeToken>& tokens)
{
    for (size_t at = text.find(L"int"); at != std::wstring_view::npos; at = text.find(L"int", at + 3u))
        tokens.push_back({{at, at + 3u}, DxUi::RichText::CodeTokenRole::Keyword});
    return true;
}

// A tokenizer that colours nothing.
bool MarkNothing(std::wstring_view, std::wstring_view, std::vector<DxUi::RichText::CodeToken>&)
{
    return true;
}

// Paints until the editor has no code ink left to prepare (each preparation turn asks for the next frame itself).
void PumpUntilCodeInkPrepared(AttachedHostWindow& window, const DxUi::RichTextEditor& editor)
{
    for (int turn = 0; turn < 64 && editor.DebugGetState().codeInkPreparationPending; ++turn)
    {
        window.PumpMessages();
        PumpFrames(window);
    }
}
} // namespace

void TestInvalidationDutyRichTextEditorCodeTokenizerReachesThePresentedImage()
{
    std::vector<std::string> failures;
    const bool ran = RunOnProbeThread([&]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the editor window is per-monitor DPI aware");
        for (const auto mode : kModes)
        {
            const bool composition = mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain;
            AttachedHostWindow window(mode, true);
            DxUi::WindowHost& host = window.Host();
            auto root              = std::make_unique<DxUi::Panel>();
            auto* editor           = root->AddChild<DxUi::RichTextEditor>();
            auto* marker           = root->AddChild<Marker>();
            editor->SetMarkdownAnalysisProfile(DxUi::RichText::MarkdownProfile::RichMarkdown);
            editor->SetMarkdownRenderingEnabled(true);
            editor->SetCodeTokenizer(&MarkInt);
            PlaceAt96Dpi(window, kClientPx);
            root->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 240.0f));
            editor->SetBounds(kControlDip);
            marker->SetBounds(kMarkerDip);
            host.SetRoot(std::move(root));
            editor->SetText(L"```cpp\nint first = 1;\nint second = 2;\nint third = first + second;\n```\n");
            window.PumpMessages();
            PumpFrames(window);
            PumpUntilCodeInkPrepared(window, *editor);
            Require(editor->DebugGetState().codeInkRangeCount == 3u, "the fence is coloured before the change");
            const std::string scene = std::format("rich text editor {}", ModeName(mode));
            std::vector<Change> changes;
            changes.push_back({"SetCodeTokenizer(none)", [editor] { editor->SetCodeTokenizer(nullptr); }});
            changes.push_back({"SetCodeTokenizer(keywords)",
                               [editor, &window]
            {
                editor->SetCodeTokenizer(&MarkInt);
                PumpUntilCodeInkPrepared(window, *editor);
            }});
            changes.push_back({"SetCodeTokenizer(colours nothing)", [editor] { editor->SetCodeTokenizer(&MarkNothing); }});
            RunChangesSeenAtOnce(window, *marker, composition, scene.c_str(), changes, failures);
        }
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    ReportFailures(failures, "W4.9: a rich text editor's code tokenizer change reaches the presented image");
}

void TestInvalidationDutyTooltipLayerInAControlTreeReachesThePresentedImage()
{
    std::vector<std::string> failures;
    const bool ran = RunOnProbeThread([&]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the tooltip window is per-monitor DPI aware");
        for (const auto mode : kModes)
        {
            const bool composition = mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain;
            AttachedHostWindow window(mode, true);
            DxUi::WindowHost& host = window.Host();
            auto root              = std::make_unique<DxUi::Panel>();
            auto* layer            = root->AddChild<DxUi::TooltipLayer>();
            auto* marker           = root->AddChild<Marker>();
            PlaceAt96Dpi(window, kClientPx);
            root->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 240.0f));
            // Small bounds: the tooltip paints at its origin, outside them.
            layer->SetBounds(D2D1::RectF(0.0f, 0.0f, 40.0f, 20.0f));
            marker->SetBounds(kMarkerDip);
            host.SetRoot(std::move(root));
            window.PumpMessages();
            PumpFrames(window);
            const std::string scene = std::format("tooltip layer {}", ModeName(mode));
            std::vector<Change> changes;
            changes.push_back({"SetTooltip (shown)", [layer] { layer->SetTooltip(L"First tooltip", D2D1::Point2F(40.0f, 60.0f)); }});
            changes.push_back({"SetTooltip (new text)", [layer] { layer->SetTooltip(L"A second, longer tooltip", D2D1::Point2F(40.0f, 60.0f)); }});
            changes.push_back({"SetTooltip (moved)", [layer] { layer->SetTooltip(L"A second, longer tooltip", D2D1::Point2F(120.0f, 140.0f)); }});
            changes.push_back({"Clear", [layer] { layer->Clear(); }});
            RunChangesSeenAtOnce(window, *marker, composition, scene.c_str(), changes, failures);
        }
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    ReportFailures(failures, "W4.9: a tooltip layer placed in a control tree reaches the presented image");
}

namespace
{
// Pumps the window's messages, with its frames, until `done` holds or `limitMs` of real time pass; whether it held.
template <typename Done> [[nodiscard]] bool PumpUntil(AttachedHostWindow& window, uint64_t limitMs, const Done& done)
{
    const uint64_t started = GetTickCount64();
    while (! done() && GetTickCount64() - started < limitMs)
    {
        window.PumpMessages(10u);
        PumpFrames(window);
        static_cast<void>(MsgWaitForMultipleObjects(0u, nullptr, FALSE, 10u, QS_ALLINPUT));
    }
    PumpFrames(window);
    return done();
}
} // namespace

void TestInvalidationDutyTooltipLayerInAControlTreeEveryMethodReachesThePresentedImage()
{
    std::vector<std::string> failures;
    const bool ran = RunOnProbeThread([&]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the tooltip window is per-monitor DPI aware");
        for (const auto mode : kModes)
        {
            const bool composition = mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain;
            AttachedHostWindow window(mode, true);
            DxUi::WindowHost& host = window.Host();
            auto root              = std::make_unique<DxUi::Panel>();
            auto* layer            = root->AddChild<DxUi::TooltipLayer>();
            auto* marker           = root->AddChild<Marker>();
            PlaceAt96Dpi(window, kClientPx);
            root->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 240.0f));
            layer->SetBounds(D2D1::RectF(0.0f, 0.0f, 40.0f, 20.0f)); // the tooltip paints at its origin, outside them
            marker->SetBounds(kMarkerDip);
            host.SetRoot(std::move(root));
            window.PumpMessages();
            PumpFrames(window);
            const std::string scene = std::format("tooltip layer {}", ModeName(mode));
            const auto now          = [&host] { return host.GetAnimationTickMs(); };
            std::vector<Change> changes;
            changes.push_back({"SetTooltip (shown)", [layer] { layer->SetTooltip(L"First tooltip", D2D1::Point2F(40.0f, 60.0f)); }});
            // Before the fix: it stayed where it was (no present; 5,840 stale pixels).
            changes.push_back({"SetTooltipDelayed (same text, moved)",
                               [layer, now] { Require(layer->SetTooltipDelayed(L"First tooltip", D2D1::Point2F(150.0f, 150.0f), now(), 400u), "it moves"); }});
            changes.push_back({"SetTooltip (back)", [layer] { layer->SetTooltip(L"First tooltip", D2D1::Point2F(40.0f, 60.0f)); }});
            // Before the fix: the shown tooltip stayed on the screen (2,920 stale pixels), and the Clear after it did not repair it.
            changes.push_back({"SetTooltipDelayed (other text, waiting)",
                               [layer, now]
            {
                Require(layer->SetTooltipDelayed(L"Second tooltip", D2D1::Point2F(40.0f, 60.0f), now(), 100000u), "the other text waits");
                Require(! layer->HasTooltip(), "nothing shows while it waits");
            }});
            changes.push_back({"Clear (waiting)", [layer] { Require(layer->Clear(), "the waiting tooltip goes"); }});
            // Before the fix: a delayed show never appeared in a tree (nothing armed its deadline, and the layer was hidden).
            changes.push_back({"SetTooltipDelayed, then its deadline",
                               [layer, now, &window]
            {
                Require(layer->SetTooltipDelayed(L"Delayed tooltip", D2D1::Point2F(100.0f, 100.0f), now(), 50u), "the show waits");
                Require(PumpUntil(window, 3000u, [layer] { return layer->HasTooltip(); }), "the delayed tooltip shows at its deadline");
            }});
            // A delayed show hides after 5 seconds: withdrawn, the tooltip stays.
            changes.push_back({"CancelHideDelay (the hide of the delayed show)", [layer] { Require(layer->CancelHideDelay(), "the hide is withdrawn"); }});
            changes.push_back({"BeginHideDelay, then its deadline",
                               [layer, now, &window]
            {
                Require(layer->BeginHideDelay(now(), 50u), "the hide waits");
                Require(PumpUntil(window, 3000u, [layer] { return ! layer->HasTooltip(); }), "the tooltip hides at its deadline");
            }});
            changes.push_back({"SetTooltipDelayed then BeginHideDelay (the show withdrawn)",
                               [layer, now]
            {
                Require(layer->SetTooltipDelayed(L"Withdrawn tooltip", D2D1::Point2F(60.0f, 120.0f), now(), 100000u), "the show waits");
                Require(layer->BeginHideDelay(now(), 50u), "the waiting show is withdrawn");
            }});
            // A value taller than the view, so the inspection scrolls.
            std::wstring inspected = L"Inspected value";
            for (int line = 2; line <= 40; ++line)
                inspected += std::format(L"\nline {}", line);
            changes.push_back({"Inspect", [layer, inspected] { Require(layer->Inspect(inspected, D2D1::Point2F(30.0f, 30.0f)), "it inspects"); }});
            changes.push_back({"HandleInspectionKey(Down)", [layer, &host] { Require(layer->HandleInspectionKey(host, VK_DOWN), "the inspection scrolls"); }});
            changes.push_back({"Inspect (same value, back to its first line)",
                               [layer, inspected] { Require(layer->Inspect(inspected, D2D1::Point2F(30.0f, 30.0f)), "it inspects again"); }});
            changes.push_back({"HandleInspectionKey(Escape)", [layer, &host] { Require(layer->HandleInspectionKey(host, VK_ESCAPE), "the inspection ends"); }});
            changes.push_back({"SetTooltip (shown again)", [layer] { layer->SetTooltip(L"Third tooltip", D2D1::Point2F(60.0f, 120.0f)); }});
            changes.push_back({"SetVisible(false)", [layer] { layer->SetVisible(false); }});
            changes.push_back({"SetVisible(true)", [layer] { layer->SetVisible(true); }});
            changes.push_back({"SetTooltip(empty)", [layer] { layer->SetTooltip(std::wstring(), D2D1::Point2F(60.0f, 120.0f)); }});
            RunChanges(window, *marker, composition, scene.c_str(), changes, failures);
        }
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    ReportFailures(failures, "W4.9: every method of a tooltip layer placed in a control tree reaches the presented image");
}

void TestInvalidationDutyUnchangedCallsPresentNoFrame()
{
    std::vector<std::string> failures;
    const bool ran = RunOnProbeThread(
        [&]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the window is per-monitor DPI aware");
        for (const auto mode : kModes)
        {
            std::vector<DxUi::TreeItemData> items = TreeItems();
            MutableTreeModel treeModel;
            treeModel.SetVisibleItems(items);
            LargeGridModel gridModel(512u, 5u, 72.0f);
            AttachedHostWindow window(mode, true);
            DxUi::WindowHost& host = window.Host();
            auto theme             = host.GetTheme();
            theme.reducedMotion    = true;
            host.SetTheme(theme);
            PlaceAt96Dpi(window, SIZE{640, 400});
            auto root    = std::make_unique<DxUi::Panel>();
            auto* tree   = root->AddChild<DxUi::Tree>();
            auto* grid   = root->AddChild<DxUi::Grid>();
            auto* editor = root->AddChild<DxUi::RichTextEditor>();
            auto* layer  = root->AddChild<DxUi::TooltipLayer>();
            tree->SetModel(&treeModel);
            grid->SetModel(&gridModel);
            grid->SetSelectionMode(DxUi::GridSelectionMode::Extended);
            grid->SetAccessibleName(L"Unchanged grid");
            editor->SetMarkdownAnalysisProfile(DxUi::RichText::MarkdownProfile::RichMarkdown);
            editor->SetMarkdownRenderingEnabled(true);
            editor->SetCodeTokenizer(&MarkInt);
            root->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 400.0f));
            tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 380.0f));
            grid->SetBounds(D2D1::RectF(210.0f, 0.0f, 420.0f, 380.0f));
            editor->SetBounds(D2D1::RectF(430.0f, 0.0f, 620.0f, 300.0f));
            layer->SetBounds(D2D1::RectF(0.0f, 0.0f, 20.0f, 20.0f));
            host.SetRoot(std::move(root));
            editor->SetText(L"```cpp\nint x = 1;\n```\n");
            Require(tree->RequestSelectVisibleItem(3u), "the tree selects");
            Require(grid->RequestSelectRow(4u, 0u), "the grid selects");
            layer->SetTooltip(L"Tip", D2D1::Point2F(300.0f, 200.0f));
            for (int settle = 0; settle < 8; ++settle)
            {
                window.PumpMessages();
                PumpFrames(window);
            }
            PumpUntilCodeInkPrepared(window, *editor);
            const HWND hwnd = window.Hwnd();
            // Each call, then every frame it asked for: the presents counted.
            const auto presentsFor = [&](const std::function<void()>& call)
            {
                const DxUi::Detail::WorkCounterScope scope;
                call();
                for (int settle = 0; settle < 4; ++settle)
                {
                    window.PumpMessages();
                    PumpFrames(window);
                }
                return scope.Delta().frame.presents;
            };
            const auto unchanged = [&](const char* what, const std::function<void()>& call)
            {
                const uint64_t presents = presentsFor(call);
                std::cout << std::format("    [W4.9] unchanged {}, {}: {} present(s)\n", ModeName(mode), what, presents);
                if (presents != 0u)
                    failures.push_back(std::format("{} {}: {} present(s) for a call that changes nothing", ModeName(mode), what, presents));
            };
            // The invalidations the duty to invalidate added (Tree, Grid, RichTextEditor) and the tooltip layer's own.
            unchanged("Tree RequestSelectVisibleItem of the selected item", [tree] { Require(tree->RequestSelectVisibleItem(3u), "the tree selects"); });
            unchanged("Tree RequestRemoveVisibleItemFromSelection of an item not selected",
                      [tree] { static_cast<void>(tree->RequestRemoveVisibleItemFromSelection(9u)); });
            unchanged("Grid RequestSelectRow of the selected row", [grid] { Require(grid->RequestSelectRow(4u, 0u), "the grid selects"); });
            unchanged("Grid RequestRemoveRowSelection of a row not selected", [grid] { static_cast<void>(grid->RequestRemoveRowSelection(9u)); });
            unchanged("Grid EnsureRowVisible of a visible row", [grid] { grid->EnsureRowVisible(1u); });
            unchanged("Grid ApplyColumnLayout of its own layout", [grid] { grid->ApplyColumnLayout(grid->CaptureColumnLayout()); });
            unchanged("Grid cell ScrollIntoView of a visible cell (RevealColumn)",
                      [hwnd]
            {
                const auto gridElement = Element(hwnd, L"Unchanged grid");
                const auto pattern     = PatternOf<IGridProvider>(*gridElement.get(), UIA_GridPatternId);
                wil::com_ptr_nothrow<IRawElementProviderSimple> cell;
                RequireSucceeded(pattern->GetItem(2, 0, cell.put()), "the grid answers a cell");
                wil::com_ptr_nothrow<IRawElementProviderFragment> fragment;
                RequireSucceeded(cell.query_to(fragment.put()), "the cell is a fragment");
                RequireSucceeded(PatternOf<IScrollItemProvider>(*fragment.get(), UIA_ScrollItemPatternId)->ScrollIntoView(), "ScrollIntoView");
            });
            unchanged("RichTextEditor SetCodeTokenizer of the same function", [editor] { editor->SetCodeTokenizer(&MarkInt); });
            unchanged("TooltipLayer SetTooltip of the same tooltip",
                      [layer] { Require(! layer->SetTooltip(L"Tip", D2D1::Point2F(300.0f, 200.0f)), "no change"); });
            unchanged("TooltipLayer SetTooltipDelayed of the shown tooltip", [layer, &host] {
                Require(! layer->SetTooltipDelayed(L"Tip", D2D1::Point2F(300.0f, 200.0f), host.GetAnimationTickMs(), 400u), "no change");
            });
            unchanged("TooltipLayer BeginHideDelay (a hide that waits)",
                      [layer, &host] { Require(layer->BeginHideDelay(host.GetAnimationTickMs(), 100000u), "it waits"); });
            unchanged("TooltipLayer SetTooltip that only withdraws the waiting hide",
                      [layer] { Require(layer->SetTooltip(L"Tip", D2D1::Point2F(300.0f, 200.0f)), "the hide is withdrawn"); });
            unchanged("TooltipLayer CancelHideDelay (none)", [layer] { Require(! layer->CancelHideDelay(), "no hide"); });
            unchanged("nothing", [] {});
            // Removed and set again: the second call changes nothing.
            static_cast<void>(presentsFor([editor] { editor->SetCodeTokenizer(nullptr); }));
            unchanged("RichTextEditor SetCodeTokenizer(none) again", [editor] { editor->SetCodeTokenizer(nullptr); });
            static_cast<void>(presentsFor([layer] { static_cast<void>(layer->Clear()); }));
            unchanged("TooltipLayer Clear (nothing to clear)", [layer] { Require(! layer->Clear(), "no change"); });
            // A callable that is not a plain function cannot be compared: setting it again prepares the colouring again (stated in
            // docs/rich-text.md). A figure, without a rule.
            const auto lambda = [](std::wstring_view language, std::wstring_view text, std::vector<DxUi::RichText::CodeToken>& tokens)
            { return MarkInt(language, text, tokens); };
            static_cast<void>(presentsFor([editor, lambda] { editor->SetCodeTokenizer(lambda); }));
            std::cout << std::format("    [W4.9] {} RichTextEditor SetCodeTokenizer of the same lambda again: {} present(s) (not comparable)\n",
                                     ModeName(mode),
                                     presentsFor([editor, lambda] { editor->SetCodeTokenizer(lambda); }));
        }
    },
        true);
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    ReportFailures(failures, "W4.9: a call that changes nothing asks for no frame");
}
namespace
{
// A control that runs `onLeave` once when the pointer leaves it: an application's hover handler that changes another control.
class ChangeOnLeave final : public DxUi::Control
{
public:
    ChangeOnLeave() noexcept
    {
        DeclarePaintOverhang();
    }
    ~ChangeOnLeave() override                      = default;
    ChangeOnLeave(const ChangeOnLeave&)            = delete;
    ChangeOnLeave& operator=(const ChangeOnLeave&) = delete;
    ChangeOnLeave(ChangeOnLeave&&)                 = delete;
    ChangeOnLeave& operator=(ChangeOnLeave&&)      = delete;
    std::function<void()> onLeave;
    size_t leaves = 0u;
    void Paint(DxUi::ControlHost&) const override
    {
    }
    bool OnMouseLeave(DxUi::ControlHost&) override
    {
        ++leaves;
        if (auto run = std::exchange(onLeave, {}))
            run();
        return false;
    }
};
} // namespace

void TestInvalidationDutyRichTextEditorSourceEditReenteredFromCaptureReleaseReachesThePresentedImage()
{
    std::vector<std::string> failures;
    size_t reentered = 0u;
    const bool ran   = RunOnProbeThread([&]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the editor window is per-monitor DPI aware");
        for (const auto mode : kModes)
        {
            const bool composition = mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain;
            AttachedHostWindow window(mode, true);
            DxUi::WindowHost& host = window.Host();
            auto root              = std::make_unique<DxUi::Panel>();
            auto* editor           = root->AddChild<DxUi::RichTextEditor>();
            auto* leave            = root->AddChild<ChangeOnLeave>();
            auto* marker           = root->AddChild<Marker>();
            editor->SetMarkdownAnalysisProfile(DxUi::RichText::MarkdownProfile::RichMarkdown);
            editor->SetMarkdownRenderingEnabled(true);
            PlaceAt96Dpi(window, kClientPx);
            root->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 240.0f));
            editor->SetBounds(kControlDip);
            leave->SetBounds(D2D1::RectF(290.0f, 10.0f, 350.0f, 60.0f));
            marker->SetBounds(kMarkerDip);
            host.SetRoot(std::move(root));
            editor->SetText(L"A paragraph with a [link](https://example.invalid/) in it.\n");
            window.PumpMessages();
            PumpFrames(window);
            const std::string scene = std::format("rich text editor {}", ModeName(mode));
            std::vector<Change> changes;
            changes.push_back({"BeginSemanticSourceEdit, re-entered from the capture release by a SetText",
                               [&, editor, leave]
            {
                const auto document = editor->GetAcknowledgedSemanticDocument(host);
                Require(document != nullptr, "the editor has a semantic document");
                size_t link = SIZE_MAX;
                for (size_t index = 0u; index < document->Elements().size() && link == SIZE_MAX; ++index)
                    if (document->Elements()[index].role == DxUi::RichText::SemanticRole::Link)
                        link = index;
                Require(link != SIZE_MAX, "the document has a link");
                // The pointer over the other control (a message to the probe window only), the editor capturing the mouse.
                bool handled = false;
                static_cast<void>(host.HandleMessage(window.Hwnd(), WM_MOUSEMOVE, 0, MAKELPARAM(300, 20), handled));
                host.CaptureMouse(editor);
                const size_t leavesBefore = leave->leaves;
                leave->onLeave            = [editor] { editor->SetText(L"Replaced while the capture was released: no link here.\n"); };
                Require(editor->BeginSemanticSourceEdit(host, document, link), "the link opens its source");
                if (leave->leaves != leavesBefore)
                    ++reentered;
            }});
            RunChangesSeenAtOnce(window, *marker, composition, scene.c_str(), changes, failures);
        }
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    std::cout << std::format("    [W4.9] the capture release re-entered the application {} time(s)\n", reentered);
    ReportFailures(failures, "W4.9: a source presentation change re-entered from its capture release reaches the presented image");
}
