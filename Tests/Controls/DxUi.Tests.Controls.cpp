#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.Forms.h"
#include "Controls.Tests.HostControlRegressions.h"
#include "Controls.Tests.IntrinsicLayout.h"
#include "Controls.Tests.LayoutScopeCallbackTwins.h"
#include "Controls.Tests.LayoutScopeCallbacks.h"
#include "Controls.Tests.LayoutScopeFailures.h"
#include "Controls.Tests.LayoutScopeTreeChanges.h"
#include "Controls.Tests.LayoutScopes.h"
#include "Controls.Tests.LocalizedLayoutFixture.h"
#include "Controls.Tests.MenuPopupReadiness.h"
#include "Controls.Tests.MenuPopupRows.h"
#include "Controls.Tests.PreparationPassInvalidations.h"
#include "Support.Tests.CountingDirect2D.h"
#include "Support.Tests.FatalChildren.h"

#include <atomic>
#include <cctype>
#include <crtdbg.h>
#include <fstream>
#include <functional>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>

namespace
{

template <typename Container> void RequireOverlayDismissalSurvivesOwnerRetirement()
{
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class RetiringOverlay final : public DxUi::Control
    {
    public:
        explicit RetiringOverlay(size_t& calls) noexcept : _calls(calls)
        {
        }
        void Paint(DxUi::ControlHost&) const override
        {
        }

    protected:
        bool DismissOverlayOnPointerDown(DxUi::ControlHost& host, D2D1_POINT_2F) override
        {
            ++_calls;
            host.SetRoot({});
            return false;
        }

    private:
        size_t& _calls;
    };
#pragma warning(pop)
    DxUi::WindowHost host;
    size_t calls = 0u;
    auto root    = std::make_unique<Container>();
    root->template AddChild<DxUi::Label>(L"Earlier sibling");
    root->template AddChild<RetiringOverlay>(calls);
    host.SetRoot(std::move(root));
    host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, 0u, MAKELPARAM(8, 8), handled));
    Require(handled && calls == 1u && ! host.GetRoot(), "overlay dismissal stops after a false-returning child retires its parent");
}

void TestPanelOverlayDismissalCanRetireItsOwner()
{
    RequireOverlayDismissalSurvivesOwnerRetirement<DxUi::Panel>();
}

void TestScrollPanelOverlayDismissalCanRetireItsOwner()
{
    RequireOverlayDismissalSurvivesOwnerRetirement<DxUi::ScrollPanel>();
}

void TestLocalizedActionLayout()
{
    RunLocalizedActionFixture([](const auto& sizes, float width, float gap, auto& bounds)
    {
        DxUi::MeasuredActionLayout result{};
        Require(SUCCEEDED(DxUi::ArrangeMeasuredActions(sizes, width, D2D1::SizeF(gap, gap), bounds, result)), "localized action layout succeeds");
        return result.heightDip;
    });
}

void TestPanelTakeChildPreservesInheritanceAndReparentsSafely()
{
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class InheritanceProbe final : public DxUi::Control
    {
    public:
        void Paint(DxUi::ControlHost&) const override
        {
        }
        size_t flowChanges    = 0u;
        size_t densityChanges = 0u;

    protected:
        void OnFlowDirectionChanged() noexcept override
        {
            ++flowChanges;
        }
        void OnDensityChanged() noexcept override
        {
            ++densityChanges;
        }
    };
#pragma warning(pop)
    DxUi::WindowHost host;
    auto root     = std::make_unique<DxUi::Panel>();
    auto* panel   = root.get();
    auto theme    = host.GetTheme();
    theme.density = DxUi::Density::Standard;
    host.SetTheme(theme);
    panel->SetFlowDirection(DxUi::FlowDirection::RightToLeft);
    panel->SetDensity(DxUi::Density::Compact);
    auto* probe = panel->AddChild<InheritanceProbe>();
    host.SetRoot(std::move(root));
    const size_t oldFlowChanges    = probe->flowChanges;
    const size_t oldDensityChanges = probe->densityChanges;
    auto child                     = panel->TakeChild(0u);
    Require(child.get() == probe && ! panel->GetLogicalChild(0u), "TakeChild leaves an empty ownership slot");
    Require(child->GetFlowDirection() == DxUi::FlowDirection::RightToLeft && child->GetDensity() == DxUi::Density::Compact,
            "detached child retains its inherited settings without an explicit override");
    Require(! child->HasExplicitFlowDirection() && ! child->HasExplicitDensity(), "extraction preserves inheritance policy");
    Require(probe->flowChanges == oldFlowChanges && probe->densityChanges == oldDensityChanges, "detaching does not announce a spurious inheritance change");
    host.SetRoot(std::move(child));
    Require(probe->GetFlowDirection() == DxUi::FlowDirection::LeftToRight && probe->GetDensity() == host.GetTheme().density,
            "promoted root adopts its new owner settings");
    Require(probe->flowChanges == oldFlowChanges + 1u && probe->densityChanges == oldDensityChanges + 1u,
            "promotion announces each changed inherited setting once");
}

// Q16 of the 10 October review: a panel whose children are swapped keeps one empty slot per TakeChild until
// CompactChildren removes them, in order; a radio group's choice stays chosen through it.
void TestPanelCompactChildrenClosesTheSlotsTakeChildLeft()
{
    DxUi::WindowHost host;
    auto root    = std::make_unique<DxUi::Panel>();
    auto* panel  = root.get();
    auto* first  = panel->AddChild<DxUi::Button>(std::wstring(L"Premier"));
    auto* second = panel->AddChild<DxUi::Button>(std::wstring(L"Deuxième"));
    auto* third  = panel->AddChild<DxUi::Button>(std::wstring(L"Troisième"));
    auto* group  = panel->AddChild<DxUi::RadioButtons>();
    auto* a      = group->AddItem(L"A");
    auto* b      = group->AddItem(L"B");
    auto* c      = group->AddItem(L"C");
    host.SetRoot(std::move(root));
    Require(panel->CompactChildren() == 0u && panel->GetLogicalChildCount() == 4u, "a panel without empty slots has nothing to compact");

    auto taken = panel->TakeChild(1u);
    Require(taken.get() == second && panel->GetLogicalChildCount() == 4u && ! panel->GetLogicalChild(1u), "TakeChild leaves its slot empty");
    Require(panel->CompactChildren() == 1u, "CompactChildren removes the one empty slot");
    Require(panel->GetLogicalChildCount() == 3u && panel->GetLogicalChild(0u) == first && panel->GetLogicalChild(1u) == third &&
                panel->GetLogicalChild(2u) == group,
            "the children keep their order without the slot");
    Require(panel->CompactChildren() == 0u, "a second compaction finds nothing to remove");

    group->SetSelectedIndex(2);
    Require(c->IsChecked(), "the third choice is chosen");
    auto takenChoice = group->TakeChild(1u);
    Require(takenChoice.get() == b && group->GetSelectedIndex() == 2, "the chosen index still counts the empty slot");
    Require(group->CompactChildren() == 1u && group->GetSelectedIndex() == 1 && c->IsChecked() && ! a->IsChecked(),
            "the chosen index follows its choice to its new place");
    group->SetSelectedIndex(0);
    auto takenChosen = group->TakeChild(0u);
    Require(takenChosen.get() == a && group->CompactChildren() == 1u && group->GetSelectedIndex() == -1 && ! c->IsChecked(),
            "a choice taken out leaves no selection behind once compacted");
}

void TestPanelTakeChildRevalidatesAfterFocusRetirement()
{
    DxUi::WindowHost host;
    auto root   = std::make_unique<DxUi::Panel>();
    auto* panel = root.get();
    auto* child = panel->AddChild<DxUi::Button>(L"Extract");
    host.SetRoot(std::move(root));
    host.SetFocusControl(child);
    host.SetOnFocusChanged([&host](DxUi::Control*) { host.SetRoot({}); });
    auto taken = panel->TakeChild(0u);
    Require(! taken && ! host.GetRoot(), "extraction stops when blur retires its owner and requested child");
}

void TestTabTakeChildKeepsMetadataAndSelectionCoherent()
{
    DxUi::TabControl tabs;
    tabs.AddTab<DxUi::Label>(L"First", L"First page");
    auto* second = tabs.AddTab<DxUi::Label>(L"Second", L"Second page");
    tabs.AddTab<DxUi::Label>(L"Third", L"Third page");
    tabs.SetSelectedIndex(1u);
    DxUi::Panel& ownership = tabs;
    auto taken             = ownership.TakeChild(1u);
    Require(taken.get() == second && tabs.GetTabCount() == 2u && tabs.GetLogicalChildCount() == 2u,
            "polymorphic extraction removes the matching tab metadata and ownership slot");
    Require(tabs.GetTabTitle(1u) == L"Third" && tabs.GetSelectedIndex() == std::optional<size_t>{1u}, "the replacement page and its tab title remain aligned");
    ownership.ClearChildren();
    Require(tabs.GetTabCount() == 0u && tabs.GetLogicalChildCount() == 0u && ! tabs.GetSelectedIndex(),
            "polymorphic clear removes tab metadata as well as its pages");
}

void TestChildAndTabExtractionPreservesReentrantHostTransfer()
{
    using namespace DxUi;
    for (const bool tabPage : {false, true})
    {
        for (const bool transferDuringCapture : {false, true})
        {
            WindowHost source;
            WindowHost destination;
            auto root    = std::make_unique<Panel>();
            auto* outer  = root.get();
            Panel* owner = tabPage ? static_cast<Panel*>(outer->AddChild<TabControl>()) : outer->AddChild<Panel>();
            auto* tabs   = dynamic_cast<TabControl*>(owner);
            Panel* page  = tabs ? tabs->AddTab<Panel>(L"Moved page") : owner->AddChild<Panel>();
            auto* slider = page->AddChild<Slider>();
            source.SetRoot(std::move(root));
            page->SetBounds(D2D1::RectF(0, 32, 300, 160));
            slider->SetBounds(D2D1::RectF(0, 40, 240, 80));
            source.SetFocusControl(slider, false);
            bool moved           = false;
            const auto moveOwner = [&]
            {
                if (moved)
                    return;
                moved = true;
                destination.SetRoot(outer->TakeChild(0u));
                destination.SetFocusControl(slider, false);
            };
            if (transferDuringCapture)
            {
                slider->SetOnChange([&](SliderChange change)
                {
                    if (change.phase == SliderChangePhase::Cancel)
                        moveOwner();
                });
                Require(slider->OnMouseDown(source, D2D1::Point2F(180, 60), false, 0u), "transfer fixture begins a captured draft");
            }
            else
            {
                source.SetOnFocusChanged([&](Control* focused)
                {
                    if (focused != slider)
                        moveOwner();
                });
            }
            auto extracted = owner->TakeChild(0u);
            const bool preserved =
                moved && ! extracted && destination.GetRoot() == owner && owner->GetLogicalChild(0u) == page && destination.GetFocusControl() == slider;
            source.SetOnFocusChanged({});
            slider->SetOnChange({});
            destination.SetFocusControl(nullptr, false);
            Require(preserved, "extraction stops when a callback transfers its live owner and focuses the requested branch in another host");
            Require(! tabs || (tabs->GetTabCount() == 1u && tabs->GetSelectedIndex() == std::optional<size_t>{0u}),
                    "aborted tab extraction preserves page metadata and selection");
        }
    }
}

void TestChildAndTabExtractionPreservesReentrantFocusRestoration()
{
    using namespace DxUi;
    for (const bool tabPage : {false, true})
    {
        WindowHost host;
        std::unique_ptr<Panel> root = tabPage ? std::unique_ptr<Panel>(std::make_unique<TabControl>()) : std::make_unique<Panel>();
        auto* owner                 = root.get();
        auto* tabs                  = dynamic_cast<TabControl*>(owner);
        Panel* page                 = tabs ? tabs->AddTab<Panel>(L"Retained page") : owner->AddChild<Panel>();
        auto* child                 = page->AddChild<Button>(L"Retained focus");
        host.SetRoot(std::move(root));
        host.SetFocusControl(child, false);
        bool restored = false;
        host.SetOnFocusChanged([&](Control* focused)
        {
            if (! restored && focused != child)
            {
                restored = true;
                host.SetFocusControl(child, false);
            }
        });
        auto extracted       = owner->TakeChild(0u);
        const bool preserved = restored && ! extracted && owner->GetLogicalChild(0u) == page && host.GetFocusControl() == child;
        host.SetOnFocusChanged({});
        host.SetFocusControl(nullptr, false);
        Require(preserved, "extraction preserves a newer callback's decision to focus the requested branch in the same host");
    }
}

void TestChildAndTabExtractionPreservesReentrantCaptureRestoration()
{
    using namespace DxUi;
    for (const bool tabPage : {false, true})
    {
        WindowHost host;
        std::unique_ptr<Panel> root = tabPage ? std::unique_ptr<Panel>(std::make_unique<TabControl>()) : std::make_unique<Panel>();
        auto* owner                 = root.get();
        auto* tabs                  = dynamic_cast<TabControl*>(owner);
        Panel* page                 = tabs ? tabs->AddTab<Panel>(L"Retained gesture") : owner->AddChild<Panel>();
        auto* slider                = page->AddChild<Slider>();
        host.SetRoot(std::move(root));
        page->SetBounds(D2D1::RectF(0, 32, 300, 160));
        slider->SetBounds(D2D1::RectF(0, 40, 240, 80));
        bool restored = false;
        slider->SetOnChange([&](SliderChange change)
        {
            if (! restored && change.phase == SliderChangePhase::Cancel)
            {
                restored = true;
                static_cast<void>(slider->OnMouseDown(host, D2D1::Point2F(200, 60), false, 0u));
            }
        });
        Require(slider->OnMouseDown(host, D2D1::Point2F(180, 60), false, 0u), "restoration fixture begins a captured draft");
        auto extracted       = owner->TakeChild(0u);
        const bool preserved = restored && ! extracted && owner->GetLogicalChild(0u) == page && host.GetCapturedControl() == slider;
        slider->SetOnChange({});
        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, WM_CANCELMODE, 0u, 0, handled));
        Require(preserved, "extraction preserves a newer gesture started by its cancellation callback");
    }
}

void TestChildAndTabExtractionPreservesFocusChosenDuringCaptureCancellation()
{
    using namespace DxUi;
    for (const bool tabPage : {false, true})
    {
        for (const bool reaffirmFocus : {false, true})
        {
            WindowHost host;
            std::unique_ptr<Panel> root = tabPage ? std::unique_ptr<Panel>(std::make_unique<TabControl>()) : std::make_unique<Panel>();
            auto* owner                 = root.get();
            auto* tabs                  = dynamic_cast<TabControl*>(owner);
            Panel* page                 = tabs ? tabs->AddTab<Panel>(L"Retained focus") : owner->AddChild<Panel>();
            auto* slider                = page->AddChild<Slider>();
            auto* alternate             = page->AddChild<Button>(L"Callback focus");
            Control* chosen             = reaffirmFocus ? static_cast<Control*>(slider) : alternate;
            host.SetRoot(std::move(root));
            page->SetBounds(D2D1::RectF(0, 32, 300, 160));
            slider->SetBounds(D2D1::RectF(0, 40, 240, 80));
            host.SetFocusControl(slider, false);
            bool choseFocus = false;
            slider->SetOnChange([&](SliderChange change)
            {
                if (change.phase == SliderChangePhase::Cancel)
                {
                    choseFocus = true;
                    host.SetFocusControl(chosen, false);
                }
            });
            Require(slider->OnMouseDown(host, D2D1::Point2F(180, 60), false, 0u), "focus-choice fixture begins a captured draft");
            auto extracted       = owner->TakeChild(0u);
            const bool preserved = choseFocus && ! extracted && owner->GetLogicalChild(0u) == page && host.GetFocusControl() == chosen;
            slider->SetOnChange({});
            host.SetFocusControl(nullptr, false);
            Require(preserved, "extraction preserves a newer focus request inside its branch during capture cancellation");
        }
    }
}

void TestChildAndTabExtractionCancelLiveSliderDrafts()
{
    using namespace DxUi;
    for (const bool tabPage : {false, true})
    {
        WindowHost host;
        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, WM_SIZE, 0u, MAKELPARAM(320, 180), handled));
        std::unique_ptr<Panel> root = tabPage ? std::unique_ptr<Panel>(std::make_unique<TabControl>()) : std::make_unique<Panel>();
        auto* owner                 = root.get();
        auto* tabs                  = dynamic_cast<TabControl*>(owner);
        Panel* page                 = tabs ? tabs->AddTab<Panel>(L"Draft page") : owner->AddChild<Panel>();
        auto* slider                = page->AddChild<Slider>();
        slider->SetValue(0.25);
        size_t cancellations = 0u;
        slider->SetOnChange([&](SliderChange change)
        {
            if (change.phase == SliderChangePhase::Cancel)
                ++cancellations;
        });
        host.SetRoot(std::move(root));
        page->SetBounds(D2D1::RectF(0, 32, 300, 160));
        slider->SetBounds(D2D1::RectF(0, 40, 240, 80));
        Require(slider->OnMouseDown(host, D2D1::Point2F(180, 60), false, 0u), "extraction fixture begins a live slider draft");
        Require(slider->GetValue() != 0.25 && host.GetCapturedControl() == slider, "draft has changed value and owns capture");
        auto extracted = owner->TakeChild(0u);
        Require(extracted.get() == page && ! host.GetCapturedControl(), "extraction transfers the page and clears its capture");
        Require(slider->GetValue() == 0.25 && cancellations == 1u, "the still-live extracted slider restores the draft exactly once before losing its host");
        Require(! slider->OnMouseMove(host, D2D1::Point2F(220, 60), 0u), "an extracted slider cannot resume the canceled drag");
    }
}

void TestPanelExtractionRevalidatesAfterCaptureCancellationRetiresOwner()
{
    using namespace DxUi;
    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* owner  = root.get();
    auto* slider = owner->AddChild<Slider>();
    slider->SetBounds(D2D1::RectF(0, 0, 240, 40));
    slider->SetOnChange([&](SliderChange change)
    {
        if (change.phase == SliderChangePhase::Cancel)
            host.SetRoot({});
    });
    host.SetRoot(std::move(root));
    Require(slider->OnMouseDown(host, D2D1::Point2F(180, 20), false, 0u), "retirement fixture begins a captured drag");
    auto extracted = owner->TakeChild(0u);
    Require(! extracted && ! host.GetRoot() && ! host.GetCapturedControl(), "extraction stops after cancellation retires the requested control and owner");
}

void TestMeasuredActionsFailureAndDirectionContracts()
{
    using namespace DxUi;
    std::array<D2D1_SIZE_F, 4> sizes{{{100.0f, 32.0f}, {}, {140.0f, 48.0f}, {240.0f, 40.0f}}};
    std::array<D2D1_RECT_F, 5> bounds{};
    bounds.back() = D2D1::RectF(9.0f, 9.0f, 9.0f, 9.0f);
    MeasuredActionLayout result{};
    Require(SUCCEEDED(ArrangeMeasuredActions(sizes, 248.0f, D2D1::SizeF(8.0f, 6.0f), bounds, result)), "measured actions fit exact-width row");
    Require(result.rowCount == 2 && result.heightDip == 94.0f, "rows use their tallest child, with no trailing gap");
    Require(bounds[0].left == 0.0f && bounds[2].left == 108.0f && bounds[2].right == 248.0f && bounds[3].top == 54.0f,
            "hidden action creates no gap and next row follows tallest action");
    Require(bounds[1].right == 0.0f && bounds.back().left == 9.0f, "hidden output empty and unused output tail untouched");
    Require(SUCCEEDED(ArrangeMeasuredActions(sizes, 248.0f, D2D1::SizeF(8.0f, 6.0f), bounds, result, FlowDirection::RightToLeft)),
            "right-to-left action flow succeeds");
    Require(bounds[0].right == 248.0f && bounds[2].left == 0.0f && bounds[3].right == 248.0f, "RTL mirrors geometry without reordering indices");
    const auto saved     = bounds;
    const auto unchanged = [&]()
    {
        return std::equal(bounds.begin(),
                          bounds.end(),
                          saved.begin(),
                          [](const auto& a, const auto& b) { return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom; }) &&
               result.rowCount == 2 && result.heightDip == 94.0f;
    };
    for (const float invalid : {0.0f, -1.0f, (std::numeric_limits<float>::infinity)(), (std::numeric_limits<float>::quiet_NaN)(), 80.0f})
    {
        Require(FAILED(ArrangeMeasuredActions(sizes, invalid, D2D1::SizeF(8.0f, 6.0f), bounds, result)) && unchanged(),
                "invalid or narrower-than-measured viewport publishes nothing");
    }
    Require(FAILED(ArrangeMeasuredActions(sizes, 248.0f, D2D1::SizeF(8.0f, 6.0f), std::span(bounds).first(3), result)) && unchanged(),
            "insufficient capacity preserves all outputs");
    sizes[0].height = (std::numeric_limits<float>::max)();
    sizes[2].height = (std::numeric_limits<float>::max)();
    sizes[3].height = (std::numeric_limits<float>::max)();
    Require(ArrangeMeasuredActions(sizes, 248.0f, D2D1::SizeF(8.0f, 6.0f), bounds, result) == HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW) && unchanged(),
            "height overflow publishes nothing");
    Require(SUCCEEDED(ArrangeMeasuredActions({}, 248.0f, {}, bounds, result)) && result.rowCount == 0 && result.heightDip == 0.0f,
            "empty group has no rows or height");
    const std::array<D2D1_SIZE_F, 2> hidden{};
    Require(SUCCEEDED(ArrangeMeasuredActions(hidden, 248.0f, {}, bounds, result)) && result.rowCount == 0 && bounds[0].right == 0.0f,
            "all-hidden group has empty geometry");

    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* button = root->AddChild<Button>(L"Conserver les deux versions du document");
    button->SetBounds(D2D1::RectF(10.0f, 20.0f, 200.0f, 100.0f));
    Require(! button->IsMultiline(), "single-line buttons remain the default");
    host.SetRoot(std::move(root));
    host.SetFocusControl(button);
    unsigned int clicks = 0;
    button->SetOnClick([&]() { ++clicks; });
    button->SetMultiline(true);
    button->SetMultiline(true);
    Require(button->IsMultiline() && button->HasFocus() && clicks == 0, "wrapping acknowledgement preserves focus and never invokes action");
    Require(button->OnKeyDown(host, VK_SPACE, 0) && clicks == 1, "wrapped button preserves keyboard invocation");
    button->SetEnabled(false);
    Require(! button->Invoke(host, false) && clicks == 1, "disabled wrapped action cannot invoke");
}

void TestGroupedGridHeaderClickTogglesCollapsedStateAndRehomesSelection()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
    grid->SetRowHeightDip(24.0f);
    grid->SetHeaderHeightDip(32.0f);
    static_cast<Panel*>(root.get())->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));

    GroupedGridModel model(6u);
    model.SetGroups({
        GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 2u},
        GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 3u, .rowCount = 2u},
    });

    CollapsibleGroupedGridDelegate delegate(model);
    grid->SetModel(&model);
    grid->SetDelegate(&delegate);
    host.SetRoot(std::move(root));
    grid->GetSelectionModel().SetSingle(model.GetStableRowId(1u));

    Require(grid->OnMouseDown(host, D2D1::Point2F(40.0f, 46.0f), false, 0), "grouped grid handles collapse toggle click");
    Require(delegate.groupToggleCount == 1u, "grouped grid reports one collapse toggle");
    Require(delegate.lastGroupStableId == 10u && delegate.lastGroupCollapsed, "grouped grid reports the collapsed group id and state");
    Require(model.IsGroupCollapsed(10u), "grouped grid delegate collapses the requested group");
    Require(delegate.selectionChangedCount == 1u, "grouped grid collapse notifies when selection moves out of a hidden row");
    Require(grid->GetSelectionModel().GetCount() == 1u, "grouped grid keeps one visible row selected after collapse");
    Require(grid->GetSelectionModel().GetOrderedSelection().front() == model.GetStableRowId(2u),
            "grouped grid rehomes selection to the nearest visible row after collapse");

    const GridVisibleWorkMetrics collapsedMetrics = grid->GetVisibleWorkMetrics();
    Require(collapsedMetrics.visibleRowCount == 4u, "grouped grid collapse updates visible-work metrics including partial rows");

    Require(grid->OnMouseDown(host, D2D1::Point2F(40.0f, 46.0f), false, 0), "grouped grid handles expand toggle click");
    Require(delegate.groupToggleCount == 2u, "grouped grid reports one expand toggle");
    Require(delegate.lastGroupStableId == 10u && ! delegate.lastGroupCollapsed, "grouped grid reports the expanded group id and state");
    Require(! model.IsGroupCollapsed(10u), "grouped grid delegate expands the requested group");
}

void TestToggleLayoutMetricsReserveTextLaneWhenLabelIsPresent()
{
    using namespace DxUi;

    Toggle toggle(L"Compare subdirectories");
    toggle.SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 40.0f));

    const ToggleLayoutMetrics metrics = toggle.GetLayoutMetrics();
    Require(! metrics.compactSwitchOnly, "labeled toggle keeps row layout");
    RequireRectHasArea(metrics.textRect, "labeled toggle preserves a text rect");
    RequireRectHasArea(metrics.trackRect, "labeled toggle preserves a track rect");
    Require(metrics.textRect.right <= metrics.trackRect.left - 8.0f, "labeled toggle reserves a gap between text and switch track");
    Require((metrics.backgroundRect.right - metrics.backgroundRect.left) >= 216.0f, "labeled toggle keeps full-row hover chrome");
}

void TestToggleStateLabelsReserveTextLaneWithoutPrimaryLabel()
{
    using namespace DxUi;

    Toggle toggle;
    toggle.SetStateLabels(L"Detailed", L"Brief");
    toggle.SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 40.0f));

    const ToggleLayoutMetrics metrics = toggle.GetLayoutMetrics();
    Require(! metrics.compactSwitchOnly, "state-labeled toggle keeps row layout without a primary label");
    RequireRectHasArea(metrics.textRect, "state-labeled toggle reserves a text rect");
    RequireRectHasArea(metrics.trackRect, "state-labeled toggle keeps a track rect");
    Require(metrics.textRect.right <= metrics.trackRect.left - 8.0f, "state-labeled toggle keeps the text lane clear of the switch track");
    Require(toggle.GetDisplayedText() == L"Detailed", "unchecked state-labeled toggle exposes the unchecked label text");
}

void TestToggleStateLabelsFollowCheckedState()
{
    using namespace DxUi;

    Toggle toggle;
    toggle.SetStateLabels(L"Descending", L"Ascending");
    Require(toggle.GetActiveStateLabel() == L"Descending", "toggle state labels expose the unchecked label first");

    toggle.SetChecked(true);
    Require(toggle.GetActiveStateLabel() == L"Ascending", "toggle state labels switch to the checked label");
    Require(toggle.GetDisplayedText() == L"Ascending", "toggle displayed text tracks the checked state label");
}

void TestFocusRingPaintPathsHandleMissingDeviceContext()
{
    using namespace DxUi;

    WindowHost host;
    auto root      = std::make_unique<Panel>();
    auto* button   = root->AddChild<Button>(L"Apply");
    auto* toggle   = root->AddChild<Toggle>(L"Enabled");
    auto* checkbox = root->AddChild<Checkbox>(L"Selected");
    button->SetBounds(D2D1::RectF(0.0f, 0.0f, 120.0f, 28.0f));
    toggle->SetBounds(D2D1::RectF(0.0f, 36.0f, 220.0f, 72.0f));
    checkbox->SetBounds(D2D1::RectF(0.0f, 80.0f, 220.0f, 112.0f));
    host.SetRoot(std::move(root));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_KEYDOWN, VK_TAB, 0, handled));

    host.SetFocusControl(button);
    button->Paint(host);
    host.SetFocusControl(toggle);
    toggle->Paint(host);
    host.SetFocusControl(checkbox);
    checkbox->Paint(host);

    Require(true, "focus-ring paint paths tolerate a missing device context");
}

void TestScrollPanelThumbGutterDragThroughWindowHost()
{
    using namespace DxUi;

    WindowHost host;
    auto root       = std::make_unique<Panel>();
    auto* scroll    = root->AddChild<ScrollPanel>();
    auto* filler    = scroll->AddChild<Panel>();
    const auto rect = D2D1::RectF(0.0f, 0.0f, 100.0f, 100.0f);
    scroll->SetBounds(rect);
    filler->SetBounds(D2D1::RectF(0.0f, 0.0f, 88.0f, 300.0f));
    scroll->SetContentHeight(300.0f);
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(rect);

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(99, 1), handled));
    Require(handled, "scroll panel handles thumb gutter mouse-down as a thumb drag");

    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(99, 50), handled));
    Require(handled, "scroll panel handles captured thumb gutter mouse-move");
    Require(scroll->GetScrollOffset() > 1.0f, "scroll panel thumb gutter drag moves the scroll offset");

    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(99, 50), handled));
    Require(handled, "scroll panel handles captured thumb gutter mouse-up");
}

void TestSliderReleasePreservesCaptureTransferredByPreview()
{
    using namespace DxUi;
    WindowHost host;
    auto root         = std::make_unique<Panel>();
    auto* slider      = root->AddChild<Slider>();
    auto* replacement = root->AddChild<Button>(L"replacement");
    slider->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 40.0f));
    slider->SetValue(50.0);
    host.SetRoot(std::move(root));
    bool armed      = false;
    size_t previews = 0u, cancellations = 0u, commits = 0u;
    slider->SetOnChange([&](SliderChange change)
    {
        if (change.phase == SliderChangePhase::Preview && armed)
        {
            ++previews;
            armed = false;
            host.CaptureMouse(replacement);
        }
        else if (change.phase == SliderChangePhase::Cancel)
            ++cancellations;
        else if (change.phase == SliderChangePhase::Commit)
            ++commits;
    });
    Require(slider->OnMouseDown(host, D2D1::Point2F(120.0f, 20.0f), false, 0u), "slider starts the original captured drag");
    armed = true;
    Require(slider->OnMouseUp(host, D2D1::Point2F(200.0f, 20.0f), false, 0u), "old release is consumed after preview transfer");
    Require(previews == 1u && cancellations == 1u && commits == 0u && host.GetCapturedControl() == replacement && slider->GetValue() == 50.0,
            "preview capture transfer cancels the old draft without releasing or committing the new gesture");
}
void TestSliderOldReleaseCannotFinishRestartedDrag()
{
    using namespace DxUi;
    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* slider = root->AddChild<Slider>();
    slider->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 40.0f));
    slider->SetValue(50.0);
    host.SetRoot(std::move(root));
    bool restart         = false;
    size_t cancellations = 0u, commits = 0u;
    slider->SetOnChange([&](SliderChange change)
    {
        if (change.phase == SliderChangePhase::Preview && restart)
        {
            restart = false;
            slider->OnCaptureLost(host);
            static_cast<void>(slider->OnMouseDown(host, D2D1::Point2F(120.0f, 20.0f), false, 0u));
        }
        else if (change.phase == SliderChangePhase::Cancel)
            ++cancellations;
        else if (change.phase == SliderChangePhase::Commit)
            ++commits;
    });
    Require(slider->OnMouseDown(host, D2D1::Point2F(120.0f, 20.0f), false, 0u), "original slider drag starts");
    restart = true;
    Require(slider->OnMouseUp(host, D2D1::Point2F(200.0f, 20.0f), false, 0u), "original release triggers cancellation and restart");
    Require(cancellations == 1u && commits == 0u && host.GetCapturedControl() == slider,
            "the reentrant replacement drag retains capture without an old commit");
    Require(slider->OnMouseUp(host, D2D1::Point2F(120.0f, 20.0f), false, 0u) && commits == 1u && ! host.GetCapturedControl(),
            "the replacement drag receives its own release and commit");
}
// Keep fatal callback symbols distinct under Release ICF and LTCG.
static std::atomic<unsigned> controlFatalOriginMarker{};
[[noreturn]] __declspec(noinline) void ScrollCallbackThrowOrigin(const std::runtime_error& error)
{
    controlFatalOriginMarker.store(206u, std::memory_order_relaxed);
    throw error;
}
void ScrollCallbackFailureFixture(unsigned fatalScenario)
{
    using namespace DxUi;
    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* scroll = root->AddChild<ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 120.0f, 100.0f));
    scroll->SetContentHeight(500.0f);
    host.SetRoot(std::move(root));
    size_t calls = 0u;
    scroll->SetOnScrollChanged([&](float value)
    {
        ++calls;
        Require(value == 32.0f, "callback observes the committed scroll offset");
        if (fatalScenario == 1u)
        {
            const std::runtime_error error("synthetic scroll observer failure");
            ScrollCallbackThrowOrigin(error);
        }
    });
    if (fatalScenario == 0u)
    {
        Require(DxUiFailureTests::ExpectFatalChild(L"scroll-callback-throw"), "scroll callback exception terminates its owned child");
        Require(DxUiFailureTests::ExpectFatalChild(L"scroll-retire-callback-throw"), "retiring scroll callback exception terminates its owned child");
    }
    scroll->SetScrollOffset(32.0f);
    Require(calls == 1u && scroll->GetScrollOffset() == 32.0f, "callback observes its committed scroll offset");
    scroll->SetOnScrollChanged([&](float)
    {
        ++calls;
        host.SetRoot({});
        if (fatalScenario == 2u)
        {
            const std::runtime_error error("synthetic retired observer failure");
            ScrollCallbackThrowOrigin(error);
        }
    });
    scroll->SetScrollOffset(48.0f);
    Require(calls == 2u && ! host.GetRoot(), "a callback may retire its owner without a stale continuation");
}
void TestScrollPanelThrowingScrollCallbackIsContained()
{
    ScrollCallbackFailureFixture(0u);
}
void TestScrollPanelScrollCallbackCanReplaceItsOwnCallable()
{
    using namespace DxUi;

    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* scroll = root->AddChild<ScrollPanel>();
    std::wstring observed;
    observed.reserve(16u);
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 120.0f, 100.0f));
    scroll->SetContentHeight(360.0f);
    host.SetRoot(std::move(root));
    scroll->SetOnScrollChanged([scroll, &observed, payload = std::make_shared<std::wstring>(L"alive")](float)
    {
        scroll->SetOnScrollChanged({});
        observed = *payload;
    });

    scroll->SetScrollOffset(32.0f);
    Require(scroll->GetScrollOffset() == 32.0f, "scroll offset updates before the notification callback");
    Require(observed == L"alive", "the active scroll callable survives resetting its member");
}

void TestScrollPanelScrollDispatchDoesNotCopyCallbackTargets()
{
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4626)
    struct Callback final
    {
        bool& rejectCopies;
        size_t& calls;
        Callback(bool& reject, size_t& count) noexcept : rejectCopies(reject), calls(count)
        {
        }
        Callback(const Callback& other) : rejectCopies(other.rejectCopies), calls(other.calls)
        {
            if (rejectCopies)
            {
                throw std::bad_alloc{};
            }
        }
        void operator()(float) const
        {
            ++calls;
        }
    };
#pragma warning(pop)

    DxUi::ScrollPanel scroll;
    scroll.SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 100.0f));
    scroll.SetContentHeight(500.0f);
    bool rejectCopies = false;
    size_t calls      = 0u;
    scroll.SetOnScrollChanged(Callback{rejectCopies, calls});
    rejectCopies = true;
    scroll.SetScrollOffset(20.0f);
    scroll.SetScrollOffset(40.0f);
    Require(calls == 2u, "scroll dispatch invokes its registered target without a throwing target copy");
}

void TestScrollPanelScrollbarTrackCallbackCanDestroyItsOwner()
{
    using namespace DxUi;

    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* scroll = root->AddChild<ScrollPanel>();
    std::wstring observed;
    observed.reserve(16u);
    const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 0.0f, 120.0f, 100.0f);
    scroll->SetBounds(bounds);
    scroll->SetContentHeight(500.0f);
    host.SetRoot(std::move(root));

    D2D1_RECT_F thumb{};
    Require(scroll->DebugGetScrollbarThumbHitRect(thumb), "scroll panel exposes its initial scrollbar thumb");
    const D2D1_POINT_2F trackPoint = D2D1::Point2F(bounds.right - 2.0f, bounds.bottom - 2.0f);
    Require(trackPoint.y > thumb.bottom, "the chosen pointer point is on the track below the thumb");
    scroll->SetOnScrollChanged([&host, &observed, payload = std::make_shared<std::wstring>(L"alive")](float)
    {
        host.SetRoot({});
        observed = *payload;
    });

    Require(scroll->OnMouseDown(host, trackPoint, false, 0u), "scrollbar track press pages the scroll panel");
    Require(! host.GetRoot(), "scrollbar track callback destroys the owning control tree");
    Require(observed == L"alive", "track callback survives owner destruction before the pointer handler tail");
}

void TestScrollPanelScrollbarDragCallbackCanDestroyItsOwner()
{
    using namespace DxUi;

    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* scroll = root->AddChild<ScrollPanel>();
    std::wstring observed;
    observed.reserve(16u);
    const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 0.0f, 120.0f, 100.0f);
    scroll->SetBounds(bounds);
    scroll->SetContentHeight(500.0f);
    host.SetRoot(std::move(root));

    D2D1_RECT_F thumb{};
    Require(scroll->DebugGetScrollbarThumbHitRect(thumb), "scroll panel exposes its initial scrollbar thumb for drag");
    const D2D1_POINT_2F downPoint = D2D1::Point2F((thumb.left + thumb.right) * 0.5f, (thumb.top + thumb.bottom) * 0.5f);
    Require(scroll->OnMouseDown(host, downPoint, false, 0u), "scrollbar thumb press begins a logical drag");
    scroll->SetOnScrollChanged([&host, &observed, payload = std::make_shared<std::wstring>(L"alive")](float)
    {
        host.SetRoot({});
        observed = *payload;
    });

    const D2D1_POINT_2F movePoint = D2D1::Point2F(downPoint.x, bounds.bottom - 2.0f);
    Require(scroll->OnMouseMove(host, movePoint, MK_LBUTTON), "scrollbar thumb drag handles the logical pointer move");
    Require(! host.GetRoot(), "scrollbar drag callback destroys the owning control tree");
    Require(observed == L"alive", "drag callback survives owner destruction before the pointer handler tail");
}

struct ScrollPanelReentrancyProbeState
{
    size_t mouseDownCount  = 0u;
    size_t mouseMoveCount  = 0u;
    size_t hoverEnterCount = 0u;
};

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class ScrollPanelClearingChild final : public DxUi::Control
{
public:
    ScrollPanelClearingChild(DxUi::ScrollPanel& owner, ScrollPanelReentrancyProbeState& state) noexcept : _owner(&owner), _state(&state)
    {
    }

    void Paint(DxUi::WindowHost& /*host*/) const override
    {
    }

    bool OnMouseDown(DxUi::WindowHost& /*host*/, D2D1_POINT_2F /*point*/, bool rightButton, UINT /*modifiers*/) override
    {
        if (rightButton)
        {
            return false;
        }

        ScrollPanelReentrancyProbeState* const state = _state;
        DxUi::ScrollPanel* const owner               = _owner;
        ++state->mouseDownCount;
        owner->ClearChildren();
        return true;
    }

    bool OnMouseMove(DxUi::WindowHost& /*host*/, D2D1_POINT_2F /*point*/, UINT /*modifiers*/) override
    {
        ++_state->mouseMoveCount;
        return true;
    }

protected:
    void OnHoverChanged(DxUi::WindowHost& host, bool hovered) override
    {
        if (hovered)
        {
            ScrollPanelReentrancyProbeState* const state = _state;
            DxUi::ScrollPanel* const owner               = _owner;
            ++state->hoverEnterCount;
            Control::OnHoverChanged(host, hovered);
            owner->ClearChildren();
            return;
        }

        Control::OnHoverChanged(host, hovered);
    }

private:
    DxUi::ScrollPanel* _owner               = nullptr;
    ScrollPanelReentrancyProbeState* _state = nullptr;
};
#pragma warning(pop)

void TestMenuBarLayoutCacheRecomputesHitRectsAfterLayoutInvalidations()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* menu = root->AddChild<MenuBar>();
    menu->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 28.0f));
    menu->SetItems({
        MenuBarItem{.text = L"File", .mnemonic = L'F', .enabled = true},
        MenuBarItem{.text = L"Edit", .mnemonic = L'E', .enabled = true},
        MenuBarItem{.text = L"View", .mnemonic = L'V', .enabled = true},
    });
    root->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 40.0f));
    host.SetRoot(std::move(root));

    RECT firstRectPx{};
    RECT secondRectPx{};
    Require(menu->TryGetItemScreenRect(host, 0u, firstRectPx), "MenuBar exposes initial first item screen rect");
    Require(menu->TryGetItemScreenRect(host, 1u, secondRectPx), "MenuBar exposes initial second item screen rect");

    const float firstCenterX  = static_cast<float>(firstRectPx.left + firstRectPx.right) * 0.5f;
    const float secondCenterX = static_cast<float>(secondRectPx.left + secondRectPx.right) * 0.5f;
    Require(menu->HitTestPoint(host, MakePointDip(D2D1::Point2F(firstCenterX, 12.0f))).value_or(SIZE_MAX) == 0u,
            "MenuBar initial cached hit rect resolves the first item");
    Require(menu->HitTestPoint(host, MakePointDip(D2D1::Point2F(secondCenterX, 12.0f))).value_or(SIZE_MAX) == 1u,
            "MenuBar initial cached hit rect resolves the second item");

    menu->SetItems({
        MenuBarItem{.text = L"Extremely wide file menu item", .mnemonic = L'F', .enabled = true},
        MenuBarItem{.text = L"Edit", .mnemonic = L'E', .enabled = true},
        MenuBarItem{.text = L"View", .mnemonic = L'V', .enabled = true},
    });
    RECT widenedFirstRectPx{};
    RECT shiftedSecondRectPx{};
    Require(menu->TryGetItemScreenRect(host, 0u, widenedFirstRectPx), "MenuBar exposes widened first item screen rect");
    Require(menu->TryGetItemScreenRect(host, 1u, shiftedSecondRectPx), "MenuBar exposes shifted second item screen rect");
    Require((widenedFirstRectPx.right - widenedFirstRectPx.left) > (firstRectPx.right - firstRectPx.left) + 20,
            "SetItems invalidation recomputes cached item width");
    Require(shiftedSecondRectPx.left > secondRectPx.left + 20, "SetItems invalidation recomputes following item hit rects");

    menu->SetBounds(D2D1::RectF(40.0f, 0.0f, 400.0f, 28.0f));
    RECT movedFirstRectPx{};
    Require(menu->TryGetItemScreenRect(host, 0u, movedFirstRectPx), "MenuBar exposes moved first item screen rect");
    Require(movedFirstRectPx.left > widenedFirstRectPx.left + 20, "bounds invalidation recomputes cached item x positions");

    menu->SetFlowDirection(FlowDirection::RightToLeft);
    RECT rtlFirstRectPx{};
    Require(menu->TryGetItemScreenRect(host, 0u, rtlFirstRectPx), "MenuBar exposes RTL first item screen rect");
    Require(rtlFirstRectPx.right > 360, "RTL invalidation recomputes cached item rects from the right edge");
}

void TestTabControlHeaderCacheRecomputesRectsAfterLayoutInvalidations()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* tabs = root->AddChild<TabControl>();
    tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 140.0f));
    tabs->AddTab<Panel>(L"Alpha");
    tabs->AddTab<Panel>(L"Bravo");
    tabs->AddTab<Panel>(L"Charlie");
    tabs->AddTab<Panel>(L"Delta");
    tabs->AddTab<Panel>(L"Echo");
    root->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 140.0f));
    host.SetRoot(std::move(root));

    const auto widthOf = [](const D2D1_RECT_F& rect) noexcept { return rect.right - rect.left; };

    Require(tabs->DebugHasOverflowButtons(), "narrow TabControl test setup starts with overflow buttons");
    const D2D1_RECT_F initialFirstRect = tabs->DebugGetTabRect(0u);
    RequireRectHasArea(initialFirstRect, "initial cached first-tab rect has area");

    Require(tabs->OnMouseWheel(host, D2D1::Point2F(110.0f, 12.0f), -120.0f, 0u), "TabControl header wheel scroll is handled");
    Require(tabs->DebugGetHeaderScrollOffsetDip() > 1.0f, "TabControl header wheel changes the scroll offset");
    const D2D1_RECT_F scrolledFirstRect = tabs->DebugGetTabRect(0u);
    Require(scrolledFirstRect.left < initialFirstRect.left - 1.0f, "scroll invalidation recomputes cached tab rect positions");

    const float beforeRenameWidth = widthOf(tabs->DebugGetTabRect(1u));
    tabs->SetTabTitle(1u, L"Bravo tab title that is deliberately much wider than the cached width");
    const float afterRenameWidth = widthOf(tabs->DebugGetTabRect(1u));
    Require(afterRenameWidth > beforeRenameWidth + 8.0f, "title invalidation recomputes cached tab rect widths");

    const float beforeClosableWidth = widthOf(tabs->DebugGetTabRect(2u));
    tabs->SetTabClosable(2u, true);
    const float afterClosableWidth = widthOf(tabs->DebugGetTabRect(2u));
    Require(afterClosableWidth > beforeClosableWidth + 4.0f, "closability invalidation recomputes cached tab rect widths");
    RequireRectHasArea(tabs->DebugGetCloseButtonRect(2u), "closability invalidation exposes the close-button rect");

    tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 1200.0f, 140.0f));
    Require(! tabs->DebugHasOverflowButtons(), "bounds invalidation recomputes overflow state for a wide header");

    tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 140.0f));
    tabs->SetFlowDirection(FlowDirection::RightToLeft);
    const D2D1_RECT_F rtlFirstRect = tabs->DebugGetTabRect(0u);
    Require(rtlFirstRect.right > 180.0f, "RTL invalidation recomputes cached tab rects from the right edge");
}

void TestTabControlLayoutRevalidatesPagesAfterCallbacks()
{
    using namespace DxUi;

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class BoundsCallbackPage final : public Panel
    {
    public:
        explicit BoundsCallbackPage(std::function<void()> onBoundsChanged) : _onBoundsChanged(std::move(onBoundsChanged))
        {
        }

    protected:
        void OnBoundsChanged() noexcept override
        {
            std::function<void()> callback = std::move(_onBoundsChanged);
            if (callback)
            {
                callback();
            }
        }

    private:
        std::function<void()> _onBoundsChanged;
    };
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class DetachingHiddenPage final : public Panel
    {
    public:
        explicit DetachingHiddenPage(std::function<void(DetachingHiddenPage&)> onHidden) : _onHidden(std::move(onHidden))
        {
        }

        void DetachInto(std::unique_ptr<Control>& outPage)
        {
            Panel* const parent = GetParent();
            if (! parent)
            {
                return;
            }
            for (std::unique_ptr<Control>& child : parent->GetChildren())
            {
                if (child.get() == this)
                {
                    outPage = std::move(child);
                    Reparent(nullptr, nullptr);
                    return;
                }
            }
        }

    protected:
        void OnHidden() noexcept override
        {
            std::function<void(DetachingHiddenPage&)> callback = std::move(_onHidden);
            if (callback)
            {
                callback(*this);
            }
        }

    private:
        std::function<void(DetachingHiddenPage&)> _onHidden;
    };
#pragma warning(pop)

    // The selected page's bounds callback removes an earlier sibling. Layout must re-find the selected page
    // instead of applying its old index to the sibling that shifted into that slot.
    {
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* tabs = root->AddChild<TabControl>();
        tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 420.0f, 180.0f));
        tabs->AddTab<Panel>(L"Alpha");
        size_t callbackCount = 0u;
        auto* beta           = tabs->AddTab<BoundsCallbackPage>(L"Bravo",
                                                                [&]
        {
            ++callbackCount;
            tabs->RemoveTab(0u);
        });
        auto* charlie        = tabs->AddTab<Panel>(L"Charlie");
        tabs->AddTab<Panel>(L"Delta");
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, 420.0f, 180.0f));
        host.SetRoot(std::move(root));

        tabs->SetSelectedIndex(1u);
        Require(callbackCount == 1u, "selected page bounds callback runs once");
        Require(tabs->GetTabCount() == 3u && tabs->GetSelectedIndex() == 0u, "removing the earlier sibling preserves the selected page identity");
        Require(tabs->GetSelectedPage() == beta && beta->IsVisible(), "the selected page remains visible after its index shifts");
        Require(! charlie->IsVisible(), "the page shifted into the selected page's old index is not made visible");
    }

    // A newly added page can hide itself, detach while remaining alive, and replace the host root. AddTab must
    // detect that its owner died during SyncLayout and avoid touching _tabs or returning the detached page as a child.
    {
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* tabs = root->AddChild<TabControl>();
        tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 420.0f, 180.0f));
        tabs->AddTab<Panel>(L"Alpha");
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, 420.0f, 180.0f));
        host.SetRoot(std::move(root));

        std::unique_ptr<Control> detachedPage;
        auto replacementRoot        = std::make_unique<Panel>();
        Panel* const replacementPtr = replacementRoot.get();
        auto* added                 = tabs->AddTab<DetachingHiddenPage>(L"Bravo",
                                                                        [&](DetachingHiddenPage& page)
        {
            page.DetachInto(detachedPage);
            host.SetRoot(std::move(replacementRoot));
        });

        Require(added == nullptr, "AddTab returns no page when its TabControl is destroyed during layout");
        Require(detachedPage != nullptr, "the hidden page can outlive the destroyed TabControl");
        Require(host.GetRoot() == replacementPtr, "the reentrant callback replaced the host root");
    }

    // Hiding the previous page can resize the tabs through a nested layout. The outer pass must use the new
    // content rectangle when it reaches the newly selected page.
    {
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* tabs = root->AddChild<TabControl>();
        tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 420.0f, 180.0f));
        size_t callbackCount = 0u;
        tabs->AddTab<DetachingHiddenPage>(L"Alpha",
                                          [&](DetachingHiddenPage&)
        {
            ++callbackCount;
            tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 720.0f, 280.0f));
        });
        auto* beta = tabs->AddTab<Panel>(L"Bravo");
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, 720.0f, 280.0f));
        host.SetRoot(std::move(root));
        tabs->SetSelectedIndex(1u);
        Require(callbackCount == 1u, "hiding the old page runs the nested resize once");
        Require(beta->GetBounds().right == 720.0f && beta->GetBounds().bottom == 280.0f, "the outer layout preserves the bounds computed by the nested resize");
    }
}

[[noreturn]] __declspec(noinline) void TabCallbackThrowOrigin(const std::runtime_error& error)
{
    controlFatalOriginMarker.store(207u, std::memory_order_relaxed);
    throw error;
}
void TabCallbackFailureFixture(unsigned fatalScenario)
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* tabs = root->AddChild<TabControl>();
    tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 180.0f));
    tabs->AddTab<Panel>(L"Alpha");
    tabs->AddTab<Panel>(L"Bravo");
    tabs->AddTab<Panel>(L"Charlie");
    tabs->SetTabClosable(1u, true);
    root->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 180.0f));
    host.SetRoot(std::move(root));
    unsigned closed = 0u;
    tabs->SetOnSelectionChanged([&](size_t)
    {
        if (fatalScenario == 1u)
        {
            const std::runtime_error error("tab selection callback failure");
            TabCallbackThrowOrigin(error);
        }
    });
    tabs->SetOnTabCloseRequested([&](size_t) -> bool
    {
        if (fatalScenario == 2u)
        {
            const std::runtime_error error("tab close request callback failure");
            TabCallbackThrowOrigin(error);
        }
        return false;
    });
    tabs->SetOnTabClosed([&](size_t) { ++closed; });
    const auto click = [&](const D2D1_RECT_F& rect)
    {
        const D2D1_POINT_2F point = D2D1::Point2F((rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f);
        static_cast<void>(tabs->OnMouseMove(host, point, 0u));
        static_cast<void>(tabs->OnMouseDown(host, point, false, 0u));
        static_cast<void>(tabs->OnMouseUp(host, point, false, 0u));
    };

    if (fatalScenario == 0u)
    {
        Require(DxUiFailureTests::ExpectFatalChild(L"tab-selection-callback-throw"), "tab selection exception terminates its owned child");
        Require(DxUiFailureTests::ExpectFatalChild(L"tab-close-request-callback-throw"), "tab close request exception terminates its owned child");
        Require(DxUiFailureTests::ExpectFatalChild(L"tab-closed-callback-throw"), "tab closed exception terminates its owned child");
    }
    click(tabs->DebugGetTabRect(1u));
    Require(tabs->GetSelectedIndex() == 1u, "tab selection succeeds");
    RequireRectHasArea(tabs->DebugGetCloseButtonRect(1u), "the selected closable tab shows its close button");
    tabs->SetOnTabClosed([&](size_t)
    {
        ++closed;
        if (fatalScenario == 3u)
        {
            const std::runtime_error error("tab closed callback failure");
            TabCallbackThrowOrigin(error);
        }
    });
    click(tabs->DebugGetCloseButtonRect(1u));
    Require(tabs->GetTabCount() == 2u && closed == 1u, "tab close publishes its notification");
}
void TestTabControlContainsThrowingCallbacks()
{
    TabCallbackFailureFixture(0u);
}
template <unsigned Scenario> void ControlsCallbackFailureChild()
{
    if constexpr (Scenario <= 2u)
        ScrollCallbackFailureFixture(Scenario);
    else
        TabCallbackFailureFixture(Scenario - 2u);
}
[[maybe_unused]] const bool controlsCallbackFailureChildrenRegistered =
    DxUiFailureTests::RegisterFatalChildCase({L"scroll-callback-throw", "ScrollCallbackThrowOrigin", ControlsCallbackFailureChild<1u>}) &&
    DxUiFailureTests::RegisterFatalChildCase({L"scroll-retire-callback-throw", "ScrollCallbackThrowOrigin", ControlsCallbackFailureChild<2u>}) &&
    DxUiFailureTests::RegisterFatalChildCase({L"tab-selection-callback-throw", "TabCallbackThrowOrigin", ControlsCallbackFailureChild<3u>}) &&
    DxUiFailureTests::RegisterFatalChildCase({L"tab-close-request-callback-throw", "TabCallbackThrowOrigin", ControlsCallbackFailureChild<4u>}) &&
    DxUiFailureTests::RegisterFatalChildCase({L"tab-closed-callback-throw", "TabCallbackThrowOrigin", ControlsCallbackFailureChild<5u>});

void TestTabControlBodyDragReleaseOverCloseButtonDoesNotCloseTab()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* tabs = root->AddChild<TabControl>();
    tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 180.0f));
    tabs->AddTab<Panel>(L"Alpha");
    tabs->AddTab<Panel>(L"Bravo");
    tabs->AddTab<Panel>(L"Charlie");
    tabs->SetTabClosable(0u, true);
    tabs->SetTabClosable(1u, true);
    tabs->SetTabClosable(2u, true);
    root->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 180.0f));
    host.SetRoot(std::move(root));

    size_t closeRequestedCount = 0u;
    std::optional<size_t> closeRequestedIndex;
    size_t closedCount = 0u;
    tabs->SetOnTabCloseRequested([&](size_t index)
    {
        ++closeRequestedCount;
        closeRequestedIndex = index;
        return false;
    });
    tabs->SetOnTabClosed([&](size_t) { ++closedCount; });

    const auto centerOf = [](const D2D1_RECT_F& rect) noexcept { return D2D1::Point2F((rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f); };

    const D2D1_RECT_F firstTabRect   = tabs->DebugGetTabRect(0u);
    const D2D1_RECT_F thirdCloseRect = tabs->DebugGetCloseButtonRect(2u);
    RequireRectHasArea(firstTabRect, "TabControl test exposes the first tab body rect");
    RequireRectHasArea(thirdCloseRect, "TabControl test exposes the third tab close-button rect");

    const D2D1_POINT_2F firstTabBodyPoint = D2D1::Point2F(firstTabRect.left + 12.0f, (firstTabRect.top + firstTabRect.bottom) * 0.5f);
    const D2D1_POINT_2F thirdClosePoint   = centerOf(thirdCloseRect);

    Require(tabs->OnMouseDown(host, firstTabBodyPoint, false, 0u), "TabControl handles body mouse-down before a tab drag");
    Require(tabs->OnMouseMove(host, thirdClosePoint, 0u), "TabControl handles drag hover over another tab's close button");
    Require(! tabs->OnMouseUp(host, thirdClosePoint, false, 0u), "TabControl body-started drag release over a close button is not a close action");

    Require(tabs->GetTabCount() == 3u, "TabControl body-started drag release over a close button leaves all tabs open");
    Require(closeRequestedCount == 0u && ! closeRequestedIndex.has_value(), "TabControl does not request close after a body-started drag");
    Require(closedCount == 0u, "TabControl does not close a tab after a body-started drag");
}

void TestTabControlReorderingPolicyPreservesStableHostIndices()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* tabs = root->AddChild<TabControl>();
    tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 180.0f));
    tabs->AddTab<Panel>(L"Folder");
    tabs->AddTab<Panel>(L"Preview");
    tabs->AddTab<Panel>(L"Terminal");
    tabs->SetTabReorderingEnabled(false);
    root->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 180.0f));
    host.SetRoot(std::move(root));

    Require(! tabs->IsTabReorderingEnabled(), "fixed-index TabControl host disables pointer reordering");
    const std::array expectedTitles{std::wstring_view(L"Folder"), std::wstring_view(L"Preview"), std::wstring_view(L"Terminal")};
    const auto centerOf = [](const D2D1_RECT_F& rect) noexcept { return D2D1::Point2F((rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f); };

    for (size_t fromIndex = 0u; fromIndex < tabs->GetTabCount(); ++fromIndex)
    {
        for (size_t toIndex = 0u; toIndex < tabs->GetTabCount(); ++toIndex)
        {
            if (fromIndex == toIndex)
            {
                continue;
            }
            const D2D1_POINT_2F fromPoint = centerOf(tabs->DebugGetTabRect(fromIndex));
            const D2D1_POINT_2F toPoint   = centerOf(tabs->DebugGetTabRect(toIndex));
            Require(tabs->OnMouseDown(host, fromPoint, false, 0u), "fixed-index TabControl handles drag-start selection");
            Require(tabs->OnMouseMove(host, toPoint, 0u), "fixed-index TabControl handles cross-tab pointer movement");
            static_cast<void>(tabs->OnMouseUp(host, toPoint, false, 0u));
            Require(tabs->GetSelectedIndex() == fromIndex, "fixed-index TabControl pointer movement preserves the selected semantic page");
            for (size_t index = 0u; index < expectedTitles.size(); ++index)
            {
                Require(tabs->GetTabTitle(index) == expectedTitles[index],
                        "fixed-index TabControl preserves every semantic tab index across drag permutations");
            }
        }
    }

    tabs->SetTabVisible(1u, false);
    Require(! tabs->IsTabVisible(1u) && tabs->GetTabTitle(2u) == L"Terminal", "hidden fixed-index tab retains later semantic indices");
    tabs->SetSelectedIndex(2u);
    Require(tabs->GetSelectedIndex() == 2u && tabs->OnKeyDown(host, VK_LEFT, 0u) && tabs->GetSelectedIndex() == 0u,
            "fixed-index TabControl keyboard navigation skips a hidden semantic tab");
}

void TestTabControlReorderingReportsStableMove()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* tabs = root->AddChild<TabControl>();
    tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 180.0f));
    tabs->AddTab<Panel>(L"Alpha");
    tabs->AddTab<Panel>(L"Bravo");
    tabs->AddTab<Panel>(L"Charlie");
    root->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 180.0f));
    host.SetRoot(std::move(root));

    std::optional<std::pair<size_t, size_t>> move;
    size_t moves = 0u;
    tabs->SetOnTabReordered([&](size_t fromIndex, size_t toIndex) noexcept
    {
        move = std::pair{fromIndex, toIndex};
        ++moves;
    });
    const D2D1_RECT_F first  = tabs->DebugGetTabRect(0u);
    const D2D1_RECT_F second = tabs->DebugGetTabRect(1u);
    const float y            = (first.top + first.bottom) * 0.5f;
    const D2D1_POINT_2F from = D2D1::Point2F((first.left + first.right) * 0.5f, y);
    Require(tabs->OnMouseDown(host, from, false, 0u), "reorder-reporting TabControl accepts the drag start");

    // CR-26 of the 10 October review: a drag that has not crossed the neighbor's midpoint moves nothing, and repeated moves
    // there never flip the order back and forth.
    for (const float x : {from.x + 8.0f, second.left + 2.0f, from.x + 10.0f, second.left + 2.0f})
        Require(tabs->OnMouseMove(host, D2D1::Point2F(x, y), 0u), "reorder-reporting TabControl accepts the drag move");
    Require(moves == 0u && tabs->GetTabTitle(0u) == L"Alpha", "a drag short of the neighbor's midpoint keeps the order");

    const D2D1_POINT_2F to = D2D1::Point2F((second.left + second.right) * 0.5f + 2.0f, y);
    Require(tabs->OnMouseMove(host, to, 0u), "reorder-reporting TabControl accepts the crossing move");
    Require(tabs->OnMouseMove(host, D2D1::Point2F(to.x + 1.0f, y), 0u), "reorder-reporting TabControl accepts a later move");
    static_cast<void>(tabs->OnMouseUp(host, to, false, 0u));
    Require(move == std::pair<size_t, size_t>{0u, 1u} && moves == 1u, "TabControl reports the exact stable from/to move once");
    Require(tabs->GetTabTitle(0u) == L"Bravo" && tabs->GetTabTitle(1u) == L"Alpha", "TabControl reorder notification matches the committed page order");

    // Passing the last tab's midpoint reaches the last slot.
    const D2D1_RECT_F last  = tabs->DebugGetTabRect(2u);
    const D2D1_RECT_F start = tabs->DebugGetTabRect(0u);
    Require(tabs->OnMouseDown(host, D2D1::Point2F((start.left + start.right) * 0.5f, y), false, 0u), "a second drag starts on the first tab");
    Require(tabs->OnMouseMove(host, D2D1::Point2F(last.right - 2.0f, y), 0u), "the drag moves past the last tab's midpoint");
    static_cast<void>(tabs->OnMouseUp(host, D2D1::Point2F(last.right - 2.0f, y), false, 0u));
    Require(tabs->GetTabTitle(2u) == L"Bravo" && move == std::pair<size_t, size_t>{0u, 2u}, "a drag past every tab reaches the last slot");
}

// W5.9 tab drag, slice 1: a tab control of four tabs on a detached host, driven through its handlers as the reorder tests
// above are. The rectangles of the tabs at rest are kept, so that a test can aim at a tab's place before the drag.
struct TabDragFixture final
{
    DxUi::WindowHost host;
    DxUi::TabControl* tabs = nullptr;
    std::vector<std::pair<size_t, size_t>> moves;
    std::vector<D2D1_RECT_F> rest;
    float y = 0.0f;
    // The tab control, once a test takes it out of its host.
    std::unique_ptr<DxUi::Control> taken;

    explicit TabDragFixture(DxUi::FlowDirection flow = DxUi::FlowDirection::LeftToRight, float width = 640.0f, size_t hidden = SIZE_MAX)
    {
        using namespace DxUi;
        auto root = std::make_unique<Panel>();
        tabs      = root->AddChild<TabControl>();
        tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, width, 180.0f));
        for (const wchar_t* title : {L"Alpha", L"Bravo", L"Charlie", L"Delta"})
            tabs->AddTab<Panel>(title);
        if (hidden != SIZE_MAX)
            tabs->SetTabVisible(hidden, false);
        tabs->SetFlowDirection(flow);
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, width, 180.0f));
        host.SetRoot(std::move(root));
        tabs->SetOnTabReordered([this](size_t from, size_t to) { moves.emplace_back(from, to); });
        for (size_t index = 0u; index < tabs->GetTabCount(); ++index)
            rest.push_back(tabs->DebugGetTabRect(index));
        y = (rest[0].top + rest[0].bottom) * 0.5f;
    }
    TabDragFixture(const TabDragFixture&)            = delete;
    TabDragFixture& operator=(const TabDragFixture&) = delete;

    // The midpoint of a tab at rest.
    [[nodiscard]] float Mid(size_t index) const noexcept
    {
        return (rest[index].left + rest[index].right) * 0.5f;
    }
    [[nodiscard]] D2D1_POINT_2F At(float x) const noexcept
    {
        return D2D1::Point2F(x, y);
    }
    // The titles in the model's order, hidden tabs included.
    [[nodiscard]] std::wstring Model() const
    {
        std::wstring order;
        for (size_t index = 0u; index < tabs->GetTabCount(); ++index)
            order.append(index == 0u ? L"" : L",").append(tabs->GetTabTitle(index));
        return order;
    }
    // The visible titles in the model's order: what the strip shows at rest.
    [[nodiscard]] std::wstring ShownModel() const
    {
        std::wstring order;
        for (size_t index = 0u; index < tabs->GetTabCount(); ++index)
            if (tabs->IsTabVisible(index))
                order.append(order.empty() ? L"" : L",").append(tabs->GetTabTitle(index));
        return order;
    }
    // The visible titles in the order the strip draws them, from its start edge (the right edge in right-to-left).
    [[nodiscard]] std::wstring Shown() const
    {
        std::vector<size_t> visible;
        for (size_t index = 0u; index < tabs->GetTabCount(); ++index)
            if (tabs->IsTabVisible(index))
                visible.push_back(index);
        const bool rtl = tabs->GetFlowDirection() == DxUi::FlowDirection::RightToLeft;
        std::sort(visible.begin(), visible.end(), [&](size_t a, size_t b) {
            return rtl ? tabs->DebugGetTabRect(a).left > tabs->DebugGetTabRect(b).left : tabs->DebugGetTabRect(a).left < tabs->DebugGetTabRect(b).left;
        });
        std::wstring order;
        for (const size_t index : visible)
            order.append(order.empty() ? L"" : L",").append(tabs->GetTabTitle(index));
        return order;
    }
    // Presses tab `index` at its middle and moves 8 DIP toward the strip's end, which starts the drag (6 DIP).
    void Start(size_t index)
    {
        const bool rtl = tabs->GetFlowDirection() == DxUi::FlowDirection::RightToLeft;
        Require(tabs->OnMouseDown(host, At(Mid(index)), false, 0u), "W5.9: a press on a tab body arms the reorder drag");
        Require(tabs->OnMouseMove(host, At(Mid(index) + (rtl ? -8.0f : 8.0f)), 0u), "W5.9: a move of 8 DIP starts the reorder drag");
    }
};

// W5.9: during a drag the strip shows the tabs as they will be after the drop, and the model (the tabs, the pages, the
// selection) does not change; the preview comes from the cached widths, without rebuilding the header layout. The slot
// follows the midpoint rule against the slots as they will be, so a pointer resting near a midpoint never flips it.
void TestTabControlDragPreviewsTheOrderWithoutChangingIt()
{
    TabDragFixture fixture;
    auto* const tabs = fixture.tabs;
    fixture.Start(0u);
    const uint64_t builds = tabs->DebugGetHeaderLayoutBuildCount();
    // One fast move past Bravo's and Charlie's midpoints passes both.
    Require(tabs->OnMouseMove(fixture.host, fixture.At(fixture.Mid(2u) + 2.0f), 0u), "W5.9: the drag move is handled");
    Require(fixture.moves.empty() && fixture.Model() == L"Alpha,Bravo,Charlie,Delta" && tabs->GetSelectedIndex() == 0u,
            "W5.9: a drag changes neither the tabs' order, nor the selection, nor calls the reorder callback before the drop");
    Require(fixture.Shown() == L"Bravo,Charlie,Alpha,Delta", "W5.9: the strip shows the dragged tab in its target slot, past both neighbours");
    // Moves of 0 to 1 DIP around the midpoint it just crossed never flip it back.
    for (const float delta : {1.0f, 0.0f, -1.0f, 0.5f, -0.5f, 1.0f, -1.0f})
    {
        Require(tabs->OnMouseMove(fixture.host, fixture.At(fixture.Mid(2u) + delta), 0u), "W5.9: a resting move is handled");
        Require(fixture.Shown() == L"Bravo,Charlie,Alpha,Delta", "W5.9: a pointer resting near a midpoint never flips the slot");
    }
    // Back to its own place (past Bravo's shown midpoint, which is where Alpha's is when the two are as wide): the strip shows
    // the original order again.
    Require(tabs->OnMouseMove(fixture.host, fixture.At(fixture.rest[0].left + 2.0f), 0u), "W5.9: the move back is handled");
    Require(fixture.Shown() == L"Alpha,Bravo,Charlie,Delta", "W5.9: a fast move back passes both neighbours again");
    Require(tabs->DebugGetHeaderLayoutBuildCount() == builds, "W5.9: the drag preview never rebuilds the header layout");
    Require(fixture.moves.empty() && fixture.Model() == L"Alpha,Bravo,Charlie,Delta", "W5.9: the model is still untouched");
}

// W5.9: the order changes once, at the drop: one reorder, one callback with the starting and the final index, wherever the
// pointer is let go (here far below the strip); a tab dropped where it started changes nothing and calls nothing. During the
// drag nothing is published to UI Automation; the drop publishes the new order.
void TestTabControlDropCommitsTheReorderOnce()
{
    using DxUi::Detail::WorkCounterScope;
    TabDragFixture fixture;
    auto* const tabs = fixture.tabs;
    fixture.Start(0u);
    const WorkCounterScope dragScope;
    Require(tabs->OnMouseMove(fixture.host, fixture.At(fixture.Mid(1u) + 2.0f), 0u) && tabs->OnMouseMove(fixture.host, fixture.At(fixture.Mid(2u) + 2.0f), 0u),
            "W5.9: the drag moves are handled");
    Require(fixture.moves.empty() && fixture.Model() == L"Alpha,Bravo,Charlie,Delta", "W5.9: a drag past two neighbours makes no callback before the drop");
    Require(dragScope.Delta().accessibility.mutations == 0u, "W5.9: a drag publishes nothing to UI Automation before the drop");
    const WorkCounterScope dropScope;
    static_cast<void>(tabs->OnMouseUp(fixture.host, D2D1::Point2F(fixture.Mid(2u) + 2.0f, 1000.0f), false, 0u));
    Require(fixture.moves == std::vector<std::pair<size_t, size_t>>{{0u, 2u}}, "W5.9: the drop makes exactly one callback, with the starting and final index");
    Require(fixture.Model() == L"Bravo,Charlie,Alpha,Delta" && tabs->GetSelectedIndex() == 2u, "W5.9: the drop moves the tab, its page and the selection");
    Require(fixture.Shown() == L"Bravo,Charlie,Alpha,Delta", "W5.9: after the drop the strip shows the model's order");
    Require(dropScope.Delta().accessibility.mutations >= 1u, "W5.9: the drop publishes the new order to UI Automation");

    // A drag that ends where it started: no reorder, no callback.
    const D2D1_RECT_F bravo   = tabs->DebugGetTabRect(0u);
    const D2D1_RECT_F charlie = tabs->DebugGetTabRect(1u);
    const float bravoMid      = (bravo.left + bravo.right) * 0.5f;
    Require(tabs->OnMouseDown(fixture.host, fixture.At(bravoMid), false, 0u), "W5.9: a second drag starts on Bravo");
    Require(tabs->OnMouseMove(fixture.host, fixture.At((charlie.left + charlie.right) * 0.5f + 2.0f), 0u) && fixture.Shown() == L"Charlie,Bravo,Alpha,Delta",
            "W5.9: the second drag passes a neighbour");
    Require(tabs->OnMouseMove(fixture.host, fixture.At(bravo.left + 2.0f), 0u) && fixture.Shown() == L"Bravo,Charlie,Alpha,Delta",
            "W5.9: the second drag comes back to its own slot");
    static_cast<void>(tabs->OnMouseUp(fixture.host, fixture.At(bravo.left + 2.0f), false, 0u));
    Require(fixture.moves.size() == 1u && fixture.Model() == L"Bravo,Charlie,Alpha,Delta",
            "W5.9: a tab dropped where it started makes no callback and no reorder");
}

// W5.9: each of these ends a drag with the order unchanged and no callback, and the strip shows the original order again:
// Escape while the control has the focus, the capture lost, reordering turned off, a structural change of the tabs (a tab
// added, removed, hidden, shown, retitled, made closable), the control disabled, hidden, resized or leaving its host. The
// release that follows drops nothing. (A DPI change is proved on the embedded host, which changes it without a window.)
void TestTabControlDragCancelsKeepTheOrder()
{
    using namespace DxUi;
    // Every cause is tried; those that fail are named before the one requirement that fails.
    std::string failed;
    const auto cancels = [&failed](const char* what, auto&& cancel, size_t hidden = SIZE_MAX)
    {
        TabDragFixture fixture(FlowDirection::LeftToRight, 640.0f, hidden);
        auto* const tabs = fixture.tabs;
        fixture.Start(0u);
        Require(tabs->OnMouseMove(fixture.host, fixture.At(fixture.Mid(2u) + 2.0f), 0u), "W5.9: the drag move is handled");
        const bool previewed = fixture.Shown() != fixture.ShownModel();
        const bool handled   = cancel(fixture);
        const bool kept =
            fixture.moves.empty() && tabs->GetTabTitle(0u) == L"Alpha" && tabs->GetTabTitle(1u) == L"Bravo" && tabs->GetTabTitle(2u) == L"Charlie";
        const bool shown = fixture.Shown() == fixture.ShownModel();
        static_cast<void>(tabs->OnMouseUp(fixture.host, fixture.At(fixture.Mid(2u) + 2.0f), false, 0u));
        const bool dropless = fixture.moves.empty() && tabs->GetTabTitle(0u) == L"Alpha";
        if (! previewed || ! handled || ! kept || ! shown || ! dropless)
            failed.append(failed.empty() ? "" : "; ")
                .append(what)
                .append(previewed ? "" : " (no preview before)")
                .append(handled ? "" : " (not handled)")
                .append(kept ? "" : " (order changed or callback)")
                .append(shown ? "" : " (strip not in the original order)")
                .append(dropless ? "" : " (the release dropped)");
    };
    cancels("Escape", [](TabDragFixture& f) { return f.tabs->OnKeyDown(f.host, VK_ESCAPE, 0u); });
    cancels("capture lost", [](TabDragFixture& f) { return f.tabs->OnCaptureLost(f.host), true; });
    cancels("reordering turned off", [](TabDragFixture& f) { return f.tabs->SetTabReorderingEnabled(false), true; });
    cancels("a tab added", [](TabDragFixture& f) { return f.tabs->AddTab<Panel>(L"Echo") != nullptr; });
    cancels("a tab removed", [](TabDragFixture& f) { return f.tabs->RemoveTab(3u), f.tabs->GetTabCount() == 3u; });
    cancels("a tab hidden", [](TabDragFixture& f) { return f.tabs->SetTabVisible(3u, false), true; });
    cancels("a tab shown", [](TabDragFixture& f) { return f.tabs->SetTabVisible(3u, true), true; }, 3u);
    cancels("a tab retitled", [](TabDragFixture& f) { return f.tabs->SetTabTitle(3u, L"Delta, renamed"), true; });
    cancels("a tab made closable", [](TabDragFixture& f) { return f.tabs->SetTabClosable(3u, true), true; });
    cancels("the control disabled", [](TabDragFixture& f) { return f.tabs->SetEnabled(false), true; });
    cancels("the control hidden", [](TabDragFixture& f) { return f.tabs->SetVisible(false), true; });
    cancels("the control resized", [](TabDragFixture& f) { return f.tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 600.0f, 180.0f)), true; });
    cancels("the control leaving its host",
            [](TabDragFixture& f)
    {
        f.taken = static_cast<Panel*>(f.host.GetRoot())->TakeChild(0u);
        return f.taken.get() == f.tabs;
    });
    if (! failed.empty())
        std::cout << "  W5.9 cancels that failed: " << failed << '\n';
    Require(failed.empty(), "W5.9: every cancel cause ends the drag with the order unchanged, no callback and the original order shown");
}

// Ctrl+Shift+Left and Right move the selected tab one place while reordering is enabled.
constexpr UINT kTabMoveKeys = MK_CONTROL | MK_SHIFT;

// One press is one drop: one reorder, the same header layouts and UI Automation mutations as a drag's release, one callback
// with (from, to), the moved tab still selected; Left and Right follow the strip, so right-to-left mirrors them.
void TestTabControlKeyboardReorderMovesTheSelectedTab()
{
    using namespace DxUi;
    using DxUi::Detail::WorkCounterScope;
    for (const FlowDirection flow : {FlowDirection::LeftToRight, FlowDirection::RightToLeft})
    {
        const bool rtl   = flow == FlowDirection::RightToLeft;
        const UINT later = rtl ? VK_LEFT : VK_RIGHT;
        const UINT back  = rtl ? VK_RIGHT : VK_LEFT;
        // The drag's drop of Alpha to the second place, as the measure of what one move does.
        TabDragFixture dragged(flow);
        dragged.Start(0u);
        Require(dragged.tabs->OnMouseMove(dragged.host, dragged.At(dragged.Mid(1u) + (rtl ? -2.0f : 2.0f)), 0u), "keyboard reorder: the drag passes Bravo");
        const uint64_t dropBuilds = dragged.tabs->DebugGetHeaderLayoutBuildCount();
        const WorkCounterScope dropScope;
        static_cast<void>(dragged.tabs->OnMouseUp(dragged.host, dragged.At(dragged.Mid(1u)), false, 0u));
        const auto dropWork        = dropScope.Delta().accessibility;
        const uint64_t dropLayouts = dragged.tabs->DebugGetHeaderLayoutBuildCount() - dropBuilds;

        TabDragFixture keyed(flow);
        const uint64_t keyBuilds = keyed.tabs->DebugGetHeaderLayoutBuildCount();
        const WorkCounterScope keyScope;
        Require(keyed.tabs->OnKeyDown(keyed.host, later, kTabMoveKeys), "keyboard reorder: the chord is handled");
        const auto keyWork = keyScope.Delta().accessibility;
        Require(keyed.Model() == L"Bravo,Alpha,Charlie,Delta" && keyed.Model() == dragged.Model() && keyed.Shown() == L"Bravo,Alpha,Charlie,Delta",
                "keyboard reorder: the selected tab moves one place toward the strip's end, as the drop does");
        Require(keyed.tabs->GetSelectedIndex() == 1u && keyed.moves == std::vector<std::pair<size_t, size_t>>{{0u, 1u}},
                "keyboard reorder: the moved tab stays selected and one callback carries the starting and final index");
        Require(keyed.tabs->DebugGetHeaderLayoutBuildCount() - keyBuilds == dropLayouts, "keyboard reorder: one move lays the header out as one drop does");
        Require(keyWork.mutations == dropWork.mutations && keyWork.recordsMarked == dropWork.recordsMarked && keyWork.mutations >= 1u,
                "keyboard reorder: one move publishes to UI Automation what one drop does");

        Require(keyed.tabs->OnKeyDown(keyed.host, back, kTabMoveKeys) && keyed.Model() == L"Alpha,Bravo,Charlie,Delta" && keyed.tabs->GetSelectedIndex() == 0u,
                "keyboard reorder: the opposite arrow moves it back");
        // An auto-repeated key: each press moves one more place.
        keyed.moves.clear();
        for (int press = 0; press < 3; ++press)
            Require(keyed.tabs->OnKeyDown(keyed.host, later, kTabMoveKeys), "keyboard reorder: a repeated press is handled");
        Require(keyed.Model() == L"Bravo,Charlie,Delta,Alpha" && keyed.tabs->GetSelectedIndex() == 3u &&
                    keyed.moves == std::vector<std::pair<size_t, size_t>>{{0u, 1u}, {1u, 2u}, {2u, 3u}},
                "keyboard reorder: three presses move three places with three callbacks");
    }
}

// Hidden tabs are passed over; at the strip's ends, and with one visible tab, the chord is handled and does nothing; with a
// long strip the moved tab is brought into view.
void TestTabControlKeyboardReorderSkipsHiddenTabsAndStopsAtTheEnds()
{
    using namespace DxUi;
    using DxUi::Detail::WorkCounterScope;
    TabDragFixture fixture(FlowDirection::LeftToRight, 640.0f, 1u);
    auto* const tabs      = fixture.tabs;
    const uint64_t builds = tabs->DebugGetHeaderLayoutBuildCount();
    const WorkCounterScope atStart;
    Require(tabs->OnKeyDown(fixture.host, VK_LEFT, kTabMoveKeys), "keyboard reorder: the chord at the strip's start is handled");
    Require(fixture.moves.empty() && fixture.Model() == L"Alpha,Bravo,Charlie,Delta" && tabs->GetSelectedIndex() == 0u &&
                tabs->DebugGetHeaderLayoutBuildCount() == builds && atStart.Delta().accessibility.mutations == 0u,
            "keyboard reorder: at the strip's start nothing moves, wraps, is laid out or published");
    Require(tabs->OnKeyDown(fixture.host, VK_RIGHT, kTabMoveKeys) && fixture.ShownModel() == L"Charlie,Alpha,Delta" && tabs->GetSelectedIndex() == 2u &&
                fixture.moves == std::vector<std::pair<size_t, size_t>>{{0u, 2u}},
            "keyboard reorder: a hidden neighbour is passed over");
    tabs->SetSelectedIndex(3u);
    fixture.moves.clear();
    Require(tabs->OnKeyDown(fixture.host, VK_RIGHT, kTabMoveKeys) && fixture.moves.empty() && tabs->GetSelectedIndex() == 3u,
            "keyboard reorder: the chord at the strip's end is handled, moves nothing and selects no other tab");
    for (size_t index = 0u; index < 3u; ++index)
        tabs->SetTabVisible(index, false);
    Require(tabs->OnKeyDown(fixture.host, VK_LEFT, kTabMoveKeys) && tabs->OnKeyDown(fixture.host, VK_RIGHT, kTabMoveKeys) && fixture.moves.empty(),
            "keyboard reorder: with one visible tab nothing moves");

    TabDragFixture narrow(FlowDirection::LeftToRight, 200.0f);
    Require(narrow.tabs->DebugHasOverflowButtons(), "keyboard reorder: the narrow strip overflows");
    for (int press = 0; press < 3; ++press)
        Require(narrow.tabs->OnKeyDown(narrow.host, VK_RIGHT, kTabMoveKeys), "keyboard reorder: the narrow strip's chord is handled");
    const D2D1_RECT_F moved = narrow.tabs->DebugGetTabRect(3u);
    // The strip's viewport ends one gap (4 DIP) before each scroll button.
    Require(narrow.tabs->DebugGetHeaderScrollOffsetDip() > 0.0f && moved.left >= narrow.tabs->DebugGetBackButtonRect().right + 4.0f - 0.01f &&
                moved.right <= narrow.tabs->DebugGetForwardButtonRect().left - 4.0f + 0.01f,
            "keyboard reorder: the moved tab is brought into view");
}

// Only Ctrl and Shift without Alt, and only while reordering is enabled: every other combination, and the chord with
// reordering off, selects as an arrow key does.
void TestTabControlKeyboardReorderNeedsTheChordAndReorderingEnabled()
{
    using namespace DxUi;
    const auto selects = [](UINT modifiers, bool enabled, const char* message)
    {
        TabDragFixture fixture;
        fixture.tabs->SetSelectedIndex(1u);
        fixture.tabs->SetTabReorderingEnabled(enabled);
        Require(fixture.tabs->OnKeyDown(fixture.host, VK_RIGHT, modifiers) && fixture.tabs->GetSelectedIndex() == 2u && fixture.moves.empty() &&
                    fixture.Model() == L"Alpha,Bravo,Charlie,Delta",
                message);
    };
    selects(kTabMoveKeys, false, "keyboard reorder: with reordering off the chord selects the neighbour as before");
    selects(MK_CONTROL, true, "keyboard reorder: Ctrl+Right selects");
    selects(MK_SHIFT, true, "keyboard reorder: Shift+Right selects");
    selects(kTabMoveKeys | kModifierAlt, true, "keyboard reorder: Ctrl+Shift+Alt+Right selects");
    selects(0u, true, "keyboard reorder: a plain arrow selects");

    TabDragFixture fixture;
    Require(fixture.tabs->OnKeyDown(fixture.host, VK_END, kTabMoveKeys) && fixture.tabs->GetSelectedIndex() == 3u &&
                fixture.tabs->OnKeyDown(fixture.host, VK_HOME, kTabMoveKeys) && fixture.tabs->GetSelectedIndex() == 0u && fixture.moves.empty(),
            "keyboard reorder: Home and End with Ctrl and Shift select as before");
}

// While a drag shows its preview the chord is handled and does nothing, and the drag still drops. A press that has not yet
// started a drag ends at a move by key: its index would name another tab.
void TestTabControlKeyboardReorderLeavesADragAlone()
{
    TabDragFixture fixture;
    auto* const tabs = fixture.tabs;
    fixture.Start(0u);
    Require(tabs->OnMouseMove(fixture.host, fixture.At(fixture.Mid(1u) + 2.0f), 0u), "keyboard reorder: the drag passes Bravo");
    Require(tabs->OnKeyDown(fixture.host, VK_RIGHT, kTabMoveKeys), "keyboard reorder: the chord during a drag is handled");
    Require(fixture.moves.empty() && fixture.Model() == L"Alpha,Bravo,Charlie,Delta" && fixture.Shown() == L"Bravo,Alpha,Charlie,Delta" &&
                tabs->GetSelectedIndex() == 0u,
            "keyboard reorder: during a drag the chord reorders and selects nothing");
    static_cast<void>(tabs->OnMouseUp(fixture.host, fixture.At(fixture.Mid(1u)), false, 0u));
    Require(fixture.moves == std::vector<std::pair<size_t, size_t>>{{0u, 1u}}, "keyboard reorder: the drag still drops");

    TabDragFixture pressed;
    Require(pressed.tabs->OnMouseDown(pressed.host, pressed.At(pressed.Mid(0u)), false, 0u), "keyboard reorder: a press on Alpha");
    Require(pressed.tabs->OnKeyDown(pressed.host, VK_RIGHT, kTabMoveKeys) && pressed.moves.size() == 1u, "keyboard reorder: the chord moves a pressed tab");
    static_cast<void>(pressed.tabs->OnMouseMove(pressed.host, pressed.At(pressed.Mid(3u) + 2.0f), MK_LBUTTON));
    static_cast<void>(pressed.tabs->OnMouseUp(pressed.host, pressed.At(pressed.Mid(3u) + 2.0f), false, 0u));
    Require(pressed.moves.size() == 1u && pressed.Model() == L"Bravo,Alpha,Charlie,Delta", "keyboard reorder: the press ended with the move");
}

// The reorder callback is application code: it may destroy the control, remove the moved tab, turn reordering off or move
// the tab again from inside itself.
void TestTabControlKeyboardReorderCallbackMayChangeTheTabs()
{
    using namespace DxUi;
    {
        TabDragFixture fixture;
        size_t calls = 0u;
        fixture.tabs->SetOnTabReordered([&](size_t, size_t)
        {
            ++calls;
            fixture.taken = static_cast<Panel*>(fixture.host.GetRoot())->TakeChild(0u);
            fixture.taken.reset();
            fixture.tabs = nullptr;
        });
        Require(fixture.tabs->OnKeyDown(fixture.host, VK_RIGHT, kTabMoveKeys) && calls == 1u && ! fixture.tabs,
                "keyboard reorder: the callback destroys the control");
    }
    {
        TabDragFixture fixture;
        size_t calls = 0u;
        fixture.tabs->SetOnTabReordered([&](size_t, size_t to)
        {
            ++calls;
            fixture.tabs->RemoveTab(to);
        });
        Require(fixture.tabs->OnKeyDown(fixture.host, VK_RIGHT, kTabMoveKeys) && calls == 1u && fixture.Model() == L"Bravo,Charlie,Delta",
                "keyboard reorder: the callback removes the moved tab");
    }
    {
        TabDragFixture fixture;
        size_t calls = 0u;
        fixture.tabs->SetOnTabReordered([&](size_t, size_t)
        {
            ++calls;
            fixture.tabs->SetTabReorderingEnabled(false);
        });
        Require(fixture.tabs->OnKeyDown(fixture.host, VK_RIGHT, kTabMoveKeys) && calls == 1u && fixture.Model() == L"Bravo,Alpha,Charlie,Delta" &&
                    fixture.tabs->OnKeyDown(fixture.host, VK_RIGHT, kTabMoveKeys) && calls == 1u && fixture.tabs->GetSelectedIndex() == 2u,
                "keyboard reorder: the callback turns reordering off: the move stands and the next chord selects");
    }
    {
        TabDragFixture fixture;
        std::vector<std::pair<size_t, size_t>> calls;
        fixture.tabs->SetOnTabReordered([&](size_t from, size_t to)
        {
            calls.emplace_back(from, to);
            if (calls.size() == 1u)
                static_cast<void>(fixture.tabs->OnKeyDown(fixture.host, VK_RIGHT, kTabMoveKeys));
        });
        Require(fixture.tabs->OnKeyDown(fixture.host, VK_RIGHT, kTabMoveKeys) && calls == std::vector<std::pair<size_t, size_t>>{{0u, 1u}, {1u, 2u}} &&
                    fixture.Model() == L"Bravo,Charlie,Alpha,Delta" && fixture.tabs->GetSelectedIndex() == 2u,
                "keyboard reorder: a move from inside the callback is a move of its own");
    }
}

// Through the window host: the chord arrives as an ordinary key press with Ctrl and Shift down.
void TestTabControlKeyboardReorderThroughTheWindowHost()
{
    using namespace DxUi;
    TabDragFixture fixture;
    fixture.host.SetFocusControl(fixture.tabs);
    bool handled = false;
    for (const WPARAM key : {WPARAM{VK_CONTROL}, WPARAM{VK_SHIFT}, WPARAM{VK_RIGHT}})
        static_cast<void>(fixture.host.HandleMessage(nullptr, WM_KEYDOWN, key, 0, handled));
    for (const WPARAM key : {WPARAM{VK_RIGHT}, WPARAM{VK_SHIFT}, WPARAM{VK_CONTROL}})
        static_cast<void>(fixture.host.HandleMessage(nullptr, WM_KEYUP, key, 0, handled));
    Require(fixture.moves == std::vector<std::pair<size_t, size_t>>{{0u, 1u}} && fixture.host.GetFocusControl() == fixture.tabs,
            "keyboard reorder: the host's key press moves the selected tab and keeps the focus");
}

// A press still held ends with a move by key, and a real window is told that its capture went (WM_CAPTURECHANGED), where the
// application may do anything: the move reads the tabs again. At the strip's end the press goes on: nothing moves.
struct TabCaptureScene final
{
    AttachedHostWindow window{DxUi::WindowHost::PresentationMode::HwndSwapChain, true};
    DxUi::TabControl* tabs = nullptr;
    std::vector<std::pair<size_t, size_t>> moves;
    std::function<void(TabCaptureScene&)> onCaptureChanged; // run once, inside the message
    size_t captureChanges = 0u;

    TabCaptureScene()
    {
        using namespace DxUi;
        auto root = std::make_unique<Panel>();
        tabs      = root->AddChild<TabControl>();
        tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 600.0f, 100.0f));
        for (const wchar_t* title : {L"Alpha", L"Bravo", L"Charlie", L"Delta"})
            tabs->AddTab<Panel>(title);
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, 600.0f, 100.0f));
        window.Host().SetRoot(std::move(root));
        tabs->SetOnTabReordered([this](size_t from, size_t to) { moves.emplace_back(from, to); });
        window.SetMessageObserver(
            [](void* context, UINT message, WPARAM, LPARAM)
        {
            auto& self = *static_cast<TabCaptureScene*>(context);
            if (message == WM_CAPTURECHANGED)
            {
                ++self.captureChanges;
                if (const auto run = std::exchange(self.onCaptureChanged, nullptr))
                    run(self);
            }
            return false;
        },
            this);
    }
    TabCaptureScene(const TabCaptureScene&)            = delete;
    TabCaptureScene& operator=(const TabCaptureScene&) = delete;
    TabCaptureScene(TabCaptureScene&&)                 = delete;
    TabCaptureScene& operator=(TabCaptureScene&&)      = delete;
    ~TabCaptureScene()
    {
        window.SetMessageObserver(nullptr, nullptr);
    }

    [[nodiscard]] D2D1_POINT_2F At(size_t index, float offset = 0.0f) const noexcept
    {
        const D2D1_RECT_F tab = tabs->DebugGetTabRect(index);
        return D2D1::Point2F((tab.left + tab.right) * 0.5f + offset, (tab.top + tab.bottom) * 0.5f);
    }
    void Press(size_t index)
    {
        Require(tabs->OnMouseDown(window.Host(), At(index), false, 0u) && GetCapture() == window.Hwnd(), "tab capture: a press captures the mouse");
        captureChanges = 0u;
    }
    // Destroys the TabControl.
    void Retire()
    {
        std::unique_ptr<DxUi::Control> taken = static_cast<DxUi::Panel*>(window.Host().GetRoot())->TakeChild(0u);
        tabs                                 = nullptr;
    }
    [[nodiscard]] std::wstring Model() const
    {
        std::wstring order;
        for (size_t index = 0u; index < tabs->GetTabCount(); ++index)
            order.append(index == 0u ? L"" : L",").append(tabs->GetTabTitle(index));
        return order;
    }
};

void TestTabControlKeyboardReorderReadsTheTabsAfterTheHeldPress()
{
    using Moves = std::vector<std::pair<size_t, size_t>>;
    std::string failed;
    const auto judge = [&](const char* what, std::function<void(TabCaptureScene&)> change, const std::wstring& order, size_t selected, const Moves& moves)
    {
        TabCaptureScene scene;
        scene.Press(0u);
        scene.onCaptureChanged = std::move(change);
        const bool handled     = scene.tabs->OnKeyDown(scene.window.Host(), VK_RIGHT, kTabMoveKeys);
        if (! handled || scene.captureChanges != 1u || scene.Model() != order || scene.tabs->GetSelectedIndex() != selected || scene.moves != moves)
            failed.append(failed.empty() ? "" : "; ").append(what);
    };
    judge("nothing changed", [](TabCaptureScene&) {}, L"Bravo,Alpha,Charlie,Delta", 1u, Moves{{0u, 1u}});
    judge("reordering turned off", [](TabCaptureScene& s) { s.tabs->SetTabReorderingEnabled(false); }, L"Alpha,Bravo,Charlie,Delta", 0u, Moves{});
    judge("the last tab selected", [](TabCaptureScene& s) { s.tabs->SetSelectedIndex(3u); }, L"Alpha,Bravo,Charlie,Delta", 3u, Moves{});
    judge("another tab selected", [](TabCaptureScene& s) { s.tabs->SetSelectedIndex(1u); }, L"Alpha,Charlie,Bravo,Delta", 2u, Moves{{1u, 2u}});
    judge("the neighbour hidden", [](TabCaptureScene& s) { s.tabs->SetTabVisible(1u, false); }, L"Bravo,Charlie,Alpha,Delta", 2u, Moves{{0u, 2u}});
    {
        TabCaptureScene scene;
        scene.Press(0u);
        scene.onCaptureChanged       = [](TabCaptureScene& s) { s.Retire(); };
        DxUi::TabControl* const tabs = scene.tabs;
        if (! tabs->OnKeyDown(scene.window.Host(), VK_RIGHT, kTabMoveKeys) || scene.tabs || ! scene.moves.empty())
            failed.append(failed.empty() ? "" : "; ").append("the control destroyed");
    }
    {
        TabCaptureScene scene;
        scene.Press(3u);
        if (! scene.tabs->OnKeyDown(scene.window.Host(), VK_RIGHT, kTabMoveKeys) || scene.captureChanges != 0u || GetCapture() != scene.window.Hwnd())
            failed.append(failed.empty() ? "" : "; ").append("the press at the strip's end did not go on");
        static_cast<void>(scene.tabs->OnMouseUp(scene.window.Host(), scene.At(3u), false, 0u));
    }
    if (! failed.empty())
        std::cout << "  keyboard reorder, the held press: " << failed << '\n';
    Require(failed.empty(), "keyboard reorder: the tabs are read again once the held press has ended");
}

// With no selected tab the chord selects a neighbour, as an arrow does; a chord while a close button is held down moves the tab and
// ends that press, whose release closes nothing (both guards).
void TestTabControlKeyboardReorderWithoutASelectionAndOnACloseButton()
{
    TabDragFixture none;
    none.tabs->SetSelectedIndex(std::nullopt);
    Require(none.tabs->OnKeyDown(none.host, VK_RIGHT, kTabMoveKeys) && none.tabs->GetSelectedIndex() == 1u && none.moves.empty() &&
                none.Model() == L"Alpha,Bravo,Charlie,Delta",
            "keyboard reorder: with no selected tab the chord selects as an arrow does");

    TabDragFixture fixture;
    size_t closed = 0u;
    for (size_t index = 0u; index < 4u; ++index)
        fixture.tabs->SetTabClosable(index, true);
    fixture.tabs->SetOnTabClosed([&](size_t) { ++closed; });
    const D2D1_RECT_F close  = fixture.tabs->DebugGetCloseButtonRect(0u);
    const D2D1_POINT_2F over = D2D1::Point2F((close.left + close.right) * 0.5f, (close.top + close.bottom) * 0.5f);
    Require(fixture.tabs->OnMouseDown(fixture.host, over, false, 0u), "keyboard reorder: a press on the selected tab's close button");
    Require(fixture.tabs->OnKeyDown(fixture.host, VK_RIGHT, kTabMoveKeys) && fixture.moves == std::vector<std::pair<size_t, size_t>>{{0u, 1u}},
            "keyboard reorder: the chord moves the tab under a held close button");
    static_cast<void>(fixture.tabs->OnMouseUp(fixture.host, over, false, 0u));
    Require(closed == 0u && fixture.Model() == L"Bravo,Alpha,Charlie,Delta", "keyboard reorder: the release closes no tab");
}

// The application destroys the TabControl while its window is told that the capture went (WM_CAPTURECHANGED), at each end of a
// reorder drag that releases it. What it proves is seen under the sanitizer: no use after free.
void TestTabControlReorderEndsLetTheApplicationRetireTheTabs()
{
    using namespace DxUi;
    const std::pair<const char*, void (*)(TabControl&, ControlHost&, D2D1_POINT_2F)> ends[]{
        {"the drop", [](TabControl& tabs, ControlHost& host, D2D1_POINT_2F at) { static_cast<void>(tabs.OnMouseUp(host, at, false, 0u)); }},
        {"Escape", [](TabControl& tabs, ControlHost& host, D2D1_POINT_2F) { static_cast<void>(tabs.OnKeyDown(host, VK_ESCAPE, 0u)); }},
        {"reordering turned off", [](TabControl& tabs, ControlHost&, D2D1_POINT_2F) { tabs.SetTabReorderingEnabled(false); }},
    };
    for (const auto& [what, end] : ends)
    {
        TabCaptureScene scene;
        scene.Press(0u);
        const D2D1_POINT_2F past = scene.At(1u, 4.0f);
        Require(scene.tabs->OnMouseMove(scene.window.Host(), past, MK_LBUTTON) && scene.tabs->DebugGetTabRect(1u).left < scene.tabs->DebugGetTabRect(0u).left,
                "tab capture: the drag passes Bravo");
        std::cout << "tab capture (" << what << "): " << std::flush;
        scene.onCaptureChanged = [](TabCaptureScene& s) { s.Retire(); };
        TabControl* const tabs = scene.tabs;
        end(*tabs, scene.window.Host(), past);
        std::cout << "retired " << ! scene.tabs << '\n';
        Require(! scene.tabs && scene.moves.empty(), "tab capture: the application retires the TabControl as the drag's capture is released");
    }
}

// A release acts on the tab that was pressed, found again, or on nothing (Specs/UI/UI_ControlsAndLayout.md, the TabControl tab
// reorder). The application changes the tabs while the mouse is held on a tab or on its close button: on a detached host, and on
// a real window that never takes the focus, whose messages are sent to it. The four titles have one width, so that the tab
// after a removed one, its close button included, slides exactly under the pointer.
struct HeldTabPressCase
{
    const char* what = "";
    bool closeButton = false; // the press is on the close button of the third tab, else on its body
    bool reordering  = false;
    void (*change)(DxUi::TabControl&);
    size_t releaseIndex = 2u; // the tab the button is released over, after the change
    std::wstring_view closed;
    std::wstring_view model;
    size_t selected = 0u;
};
inline const HeldTabPressCase kHeldTabPressCases[]{
    // The third tab goes: the fourth, selected in its place, is under the pointer.
    {"close button, the pressed tab removed", true, false, [](DxUi::TabControl& t) { t.RemoveTab(2u); }, 2u, L"", L"Tab 1,Tab 2,Tab 4", 2u},
    {"close button, the pressed tab taken", true, true, [](DxUi::TabControl& t) { static_cast<void>(t.TakeTab(2u)); }, 2u, L"", L"Tab 1,Tab 2,Tab 4", 2u},
    {"close button, a tab before it removed and the next selected",
     true,
     false,
     [](DxUi::TabControl& t)
{
    t.RemoveTab(0u);
    t.SetSelectedIndex(2u);
},
     2u,
     L"",
     L"Tab 2,Tab 3,Tab 4",
     2u},
    {"close button, a tab before it removed", true, false, [](DxUi::TabControl& t) { t.RemoveTab(0u); }, 1u, L"Tab 3", L"Tab 2,Tab 4", 1u},
    {"close button, the tab after it removed", true, false, [](DxUi::TabControl& t) { t.RemoveTab(3u); }, 2u, L"Tab 3", L"Tab 1,Tab 2", 1u},
    {"close button, the pressed tab hidden", true, false, [](DxUi::TabControl& t) { t.SetTabVisible(2u, false); }, 3u, L"", L"Tab 1,Tab 2,Tab 3,Tab 4", 0u},
    {"close button, a tab before it removed and the pressed one hidden",
     true,
     false,
     [](DxUi::TabControl& t)
{
    t.RemoveTab(0u);
    t.SetTabVisible(1u, false);
    t.SetSelectedIndex(2u);
},
     2u,
     L"",
     L"Tab 2,Tab 3,Tab 4",
     2u},
    {"body, the pressed tab removed",
     false,
     false,
     [](DxUi::TabControl& t)
{
    t.RemoveTab(2u);
    t.SetSelectedIndex(0u);
},
     2u,
     L"",
     L"Tab 1,Tab 2,Tab 4",
     0u},
    {"body, a tab before it removed",
     false,
     false,
     [](DxUi::TabControl& t)
{
    t.RemoveTab(0u);
    t.SetSelectedIndex(0u);
},
     1u,
     L"",
     L"Tab 2,Tab 3,Tab 4",
     1u},
    {"body of a tab that can be dragged, the pressed tab removed",
     false,
     true,
     [](DxUi::TabControl& t)
{
    t.RemoveTab(2u);
    t.SetSelectedIndex(0u);
},
     2u,
     L"",
     L"Tab 1,Tab 2,Tab 4",
     0u},
};

std::wstring TabTitles(const DxUi::TabControl& tabs)
{
    std::wstring order;
    for (size_t index = 0u; index < tabs.GetTabCount(); ++index)
        order.append(index == 0u ? L"" : L",").append(tabs.GetTabTitle(index));
    return order;
}

// Four closable tabs of one width, the third selected; `closed` names the tabs whose close was asked.
void EqualClosableTabs(DxUi::TabControl& tabs, bool reordering, std::wstring& closed)
{
    for (size_t index = 0u; index < tabs.GetTabCount(); ++index)
    {
        tabs.SetTabTitle(index, std::format(L"Tab {}", index + 1u));
        tabs.SetTabClosable(index, true);
    }
    tabs.SetTabReorderingEnabled(reordering);
    tabs.SetSelectedIndex(2u);
    tabs.SetOnTabCloseRequested([&tabs, &closed](size_t index)
    {
        closed.append(tabs.GetTabTitle(index));
        return false;
    });
}

D2D1_POINT_2F HeldPressPoint(const DxUi::TabControl& tabs, size_t index, bool closeButton)
{
    const D2D1_RECT_F at = closeButton ? tabs.DebugGetCloseButtonRect(index) : tabs.DebugGetTabRect(index);
    return D2D1::Point2F((at.left + at.right) * 0.5f, (at.top + at.bottom) * 0.5f);
}

// Sends a mouse message to a test's own window at a point in DIPs.
void SendTabPointer(AttachedHostWindow& window, UINT message, WPARAM buttons, D2D1_POINT_2F at)
{
    const float scale = static_cast<float>(window.Host().GetDpi()) / 96.0f;
    static_cast<void>(
        SendMessageW(window.Hwnd(), message, buttons, MAKELPARAM(static_cast<int>(std::lround(at.x * scale)), static_cast<int>(std::lround(at.y * scale)))));
}

void TestTabControlReleaseActsOnThePressedTabOrOnNothing()
{
    using namespace DxUi;
    std::string failed;
    const auto judge = [&](const HeldTabPressCase& at, const char* host, const TabControl& tabs, const std::wstring& closed)
    {
        if (closed == at.closed && TabTitles(tabs) == at.model && tabs.GetSelectedIndex() == at.selected)
            return;
        std::wcout << L"  held press: closed '" << closed << L"', tabs " << TabTitles(tabs) << L", selected " << tabs.GetSelectedIndex().value_or(99u) << L'\n';
        failed.append(failed.empty() ? "" : "; ").append(host).append(": ").append(at.what);
    };
    for (const HeldTabPressCase& at : kHeldTabPressCases)
    {
        {
            TabDragFixture fixture;
            std::wstring closed;
            EqualClosableTabs(*fixture.tabs, at.reordering, closed);
            Require(fixture.tabs->OnMouseDown(fixture.host, HeldPressPoint(*fixture.tabs, 2u, at.closeButton), false, 0u), "held press: the press is handled");
            at.change(*fixture.tabs);
            static_cast<void>(fixture.tabs->OnMouseUp(fixture.host, HeldPressPoint(*fixture.tabs, at.releaseIndex, at.closeButton), false, 0u));
            judge(at, "detached host", *fixture.tabs, closed);
        }
        {
            TabCaptureScene scene;
            std::wstring closed;
            scene.tabs->SetFocusable(false); // a press that takes no focus on its window
            EqualClosableTabs(*scene.tabs, at.reordering, closed);
            SendTabPointer(scene.window, WM_LBUTTONDOWN, MK_LBUTTON, HeldPressPoint(*scene.tabs, 2u, at.closeButton));
            Require(GetCapture() == scene.window.Hwnd(), "held press: the press captures the mouse");
            at.change(*scene.tabs);
            SendTabPointer(scene.window, WM_LBUTTONUP, 0u, HeldPressPoint(*scene.tabs, at.releaseIndex, at.closeButton));
            judge(at, "window", *scene.tabs, closed);
        }
    }
    if (! failed.empty())
        std::cout << "  held press: " << failed << '\n';
    Require(failed.empty(), "a release acts on the tab that was pressed or on nothing");
}

// The press selects its tab first, and the application's selection callback may change the tabs: the gesture that starts after it
// is the pressed tab's, wherever it is, and none when the tab is gone.
void TestTabControlPressNamesItsTabAfterTheSelectionCallback()
{
    TabDragFixture moved;
    moved.tabs->SetOnSelectionChanged([&](size_t) { moved.tabs->RemoveTab(0u); });
    Require(moved.tabs->OnMouseDown(moved.host, moved.At(moved.Mid(1u)), false, 0u) && moved.Model() == L"Bravo,Charlie,Delta",
            "tab press: the selection callback removes a tab before the pressed one");
    moved.tabs->SetOnSelectionChanged(nullptr);
    const float end = moved.tabs->DebugGetTabRect(1u).right - 2.0f;
    static_cast<void>(moved.tabs->OnMouseMove(moved.host, moved.At(end), 0u));
    static_cast<void>(moved.tabs->OnMouseUp(moved.host, moved.At(end), false, 0u));
    Require(moved.Model() == L"Charlie,Bravo,Delta" && moved.moves == std::vector<std::pair<size_t, size_t>>{{0u, 1u}},
            "tab press: the drag that follows moves the pressed tab");

    TabDragFixture gone;
    gone.tabs->SetOnSelectionChanged([&](size_t) { gone.tabs->RemoveTab(1u); });
    static_cast<void>(gone.tabs->OnMouseDown(gone.host, gone.At(gone.Mid(1u)), false, 0u));
    static_cast<void>(gone.tabs->OnMouseMove(gone.host, gone.At(gone.Mid(3u)), 0u));
    static_cast<void>(gone.tabs->OnMouseUp(gone.host, gone.At(gone.Mid(3u)), false, 0u));
    Require(gone.Model() == L"Alpha,Charlie,Delta" && gone.moves.empty(), "tab press: a pressed tab that is gone starts no drag of another");
}

// A move by key ends the held press, whose window is told that the capture went: there the application moves the control to
// another host. Nothing moves, and the next chord, on the new host, moves the tab. A guard of the order alone: it does not show
// that the host the control left is asked nothing more.
void TestTabControlKeyboardReorderLeavesAHostItLeft()
{
    using namespace DxUi;
    TabCaptureScene scene;
    WindowHost other;
    TabControl* const tabs = scene.tabs;
    static_cast<void>(tabs->OnMouseMove(scene.window.Host(), scene.At(0u), 0u)); // a hovered tab
    scene.Press(0u);
    scene.onCaptureChanged = [&other](TabCaptureScene& s) { other.SetRoot(static_cast<Panel*>(s.window.Host().GetRoot())->TakeChild(0u)); };
    Require(tabs->OnKeyDown(scene.window.Host(), VK_RIGHT, kTabMoveKeys) && scene.captureChanges == 1u, "keyboard reorder: the held press ends");
    Require(scene.moves.empty() && scene.Model() == L"Alpha,Bravo,Charlie,Delta", "keyboard reorder: nothing moves on another host");
    Require(tabs->OnKeyDown(other, VK_RIGHT, kTabMoveKeys) && scene.moves == std::vector<std::pair<size_t, size_t>>{{0u, 1u}},
            "keyboard reorder: the next chord moves the tab on the host the control is on");
    other.SetRoot({});
}

// A change of the tabs or of the control ends a reorder drag, and the window is told that the capture went, where the application
// destroys the TabControl: the change stops there. The embedded twin (TestTabReorderGlideCausesLetTheApplicationRetireTheTabs)
// has no window capture. What it proves is seen under the sanitizer: no use after free.
void TestTabControlChangesThatEndADragLetTheApplicationRetireTheTabs()
{
    using namespace DxUi;
    struct Cause
    {
        const char* what = "";
        void (*run)(TabCaptureScene&, TabControl&);
    };
    static constexpr Cause kCauses[]{
        {"disabled", [](TabCaptureScene&, TabControl& t) { t.SetEnabled(false); }},
        {"hidden", [](TabCaptureScene&, TabControl& t) { t.SetVisible(false); }},
        {"hidden with its parent", [](TabCaptureScene& s, TabControl&) { s.window.Host().GetRoot()->SetVisible(false); }},
        {"new bounds", [](TabCaptureScene&, TabControl& t) { t.SetBounds(D2D1::RectF(0.0f, 0.0f, 580.0f, 100.0f)); }},
        {"right to left", [](TabCaptureScene&, TabControl& t) { t.SetFlowDirection(FlowDirection::RightToLeft); }},
        {"its parent right to left", [](TabCaptureScene& s, TabControl&) { s.window.Host().GetRoot()->SetFlowDirection(FlowDirection::RightToLeft); }},
        {"compact", [](TabCaptureScene&, TabControl& t) { t.SetDensity(Density::Compact); }},
        {"its parent compact", [](TabCaptureScene& s, TabControl&) { s.window.Host().GetRoot()->SetDensity(Density::Compact); }},
        {"a tab retitled", [](TabCaptureScene&, TabControl& t) { t.SetTabTitle(1u, L"A longer title"); }},
        {"a tab made closable", [](TabCaptureScene&, TabControl& t) { t.SetTabClosable(1u, true); }},
        {"a tab hidden", [](TabCaptureScene&, TabControl& t) { t.SetTabVisible(2u, false); }},
        {"the dragged tab hidden", [](TabCaptureScene&, TabControl& t) { t.SetTabVisible(0u, false); }},
        {"a tab added", [](TabCaptureScene&, TabControl& t) { static_cast<void>(t.AddTab<Panel>(L"Echo")); }},
        {"a tab removed", [](TabCaptureScene&, TabControl& t) { t.RemoveTab(3u); }},
        {"the dragged tab removed", [](TabCaptureScene&, TabControl& t) { t.RemoveTab(0u); }},
        {"the children cleared", [](TabCaptureScene&, TabControl& t) { t.ClearChildren(); }},
    };
    for (const Cause& cause : kCauses)
    {
        TabCaptureScene scene;
        scene.Press(0u);
        const D2D1_POINT_2F past = scene.At(1u, 4.0f);
        Require(scene.tabs->OnMouseMove(scene.window.Host(), past, MK_LBUTTON), "tab capture: the drag passes Bravo");
        std::cout << "tab capture (" << cause.what << "): " << std::flush;
        scene.onCaptureChanged = [](TabCaptureScene& s) { s.Retire(); };
        TabControl* const tabs = scene.tabs;
        cause.run(scene, *tabs);
        std::cout << "retired " << ! scene.tabs << '\n';
        Require(! scene.tabs && scene.moves.empty(), "tab capture: the application retires the TabControl as a change ends the drag");
    }
}

// The same change with an application that removes another tab as the capture goes: the change is made on the tab it names, and on
// none when that tab went.
void TestTabControlChangesThatEndADragReadTheTabsAgain()
{
    TabCaptureScene hidden;
    hidden.Press(3u);
    hidden.onCaptureChanged = [](TabCaptureScene& s) { s.tabs->RemoveTab(0u); };
    hidden.tabs->SetTabVisible(3u, false); // the pressed and selected tab, the last one
    Require(hidden.Model() == L"Bravo,Charlie,Delta" && ! hidden.tabs->IsTabVisible(2u) && hidden.tabs->GetSelectedIndex() &&
                hidden.tabs->IsTabVisible(hidden.tabs->GetSelectedIndex().value()),
            "tab capture: a tab hidden while the application removes another leaves a shown tab selected");

    TabCaptureScene retitled;
    retitled.Press(3u);
    retitled.onCaptureChanged = [](TabCaptureScene& s) { s.tabs->RemoveTab(3u); };
    retitled.tabs->SetTabTitle(3u, L"A longer title");
    Require(retitled.Model() == L"Alpha,Bravo,Charlie", "tab capture: a tab retitled while the application removes it");
}

// A second mouse button pressed and released while a tab is dragged leaves the drag alone: the gesture, the capture and the
// preview go on, and the left button's release drops once. The messages are sent to a real window that never takes the focus.
void TestTabControlRightClickLeavesATabGestureAlone()
{
    using namespace DxUi;
    {
        TabCaptureScene scene;
        scene.tabs->SetFocusable(false); // a press that takes no focus on its window
        SendTabPointer(scene.window, WM_LBUTTONDOWN, MK_LBUTTON, scene.At(0u));
        const D2D1_POINT_2F past = scene.At(1u, 4.0f);
        SendTabPointer(scene.window, WM_MOUSEMOVE, MK_LBUTTON, past);
        const D2D1_RECT_F alpha   = scene.tabs->DebugGetTabRect(0u);
        const D2D1_RECT_F bravo   = scene.tabs->DebugGetTabRect(1u);
        const auto previewIsShown = [&]
        {
            return scene.tabs->DebugGetTabRect(0u).left == alpha.left && scene.tabs->DebugGetTabRect(1u).left == bravo.left && bravo.left < alpha.left &&
                   GetCapture() == scene.window.Hwnd() && scene.window.Host().GetCapturedControl() == scene.tabs && scene.moves.empty();
        };
        Require(previewIsShown(), "second button: the drag shows its preview and holds the capture");
        scene.captureChanges = 0u;
        SendTabPointer(scene.window, WM_RBUTTONDOWN, MK_LBUTTON | MK_RBUTTON, past);
        Require(previewIsShown(), "second button: a right press leaves the drag alone");
        SendTabPointer(scene.window, WM_RBUTTONUP, MK_LBUTTON, past);
        Require(previewIsShown() && scene.captureChanges == 0u, "second button: a right release leaves the drag, its capture and its preview");
        // The drag still follows the pointer.
        SendTabPointer(scene.window, WM_MOUSEMOVE, MK_LBUTTON, scene.At(2u, 4.0f));
        SendTabPointer(scene.window, WM_LBUTTONUP, 0u, past);
        Require(scene.moves == std::vector<std::pair<size_t, size_t>>{{0u, 2u}} && scene.Model() == L"Bravo,Charlie,Alpha,Delta" &&
                    GetCapture() != scene.window.Hwnd() && ! scene.window.Host().GetCapturedControl(),
                "second button: the left release drops once and lets the capture go");
    }
    // A press on a close button and a press on a tab that has not moved go on too.
    for (const bool closeButton : {true, false})
    {
        TabCaptureScene scene;
        std::wstring closed;
        scene.tabs->SetFocusable(false);
        EqualClosableTabs(*scene.tabs, true, closed);
        const D2D1_POINT_2F over = HeldPressPoint(*scene.tabs, 2u, closeButton);
        SendTabPointer(scene.window, WM_LBUTTONDOWN, MK_LBUTTON, over);
        SendTabPointer(scene.window, WM_RBUTTONDOWN, MK_LBUTTON | MK_RBUTTON, over);
        SendTabPointer(scene.window, WM_RBUTTONUP, MK_LBUTTON, over);
        Require(GetCapture() == scene.window.Hwnd(), "second button: the press keeps its capture");
        SendTabPointer(scene.window, WM_LBUTTONUP, 0u, over);
        Require(closed == (closeButton ? L"Tab 3" : L"") && scene.moves.empty(), "second button: the left release acts on the pressed tab");
    }
    // A right click with no gesture is not the TabControl's.
    TabCaptureScene idle;
    idle.tabs->SetFocusable(false);
    SendTabPointer(idle.window, WM_RBUTTONDOWN, MK_RBUTTON, idle.At(1u));
    SendTabPointer(idle.window, WM_RBUTTONUP, 0u, idle.At(1u));
    Require(idle.tabs->GetSelectedIndex() == 0u && GetCapture() != idle.window.Hwnd(), "second button: a right click alone selects and holds nothing");
}

// A drag whose left release never reaches the window ends when the right button's release leaves no button down, and when the
// pointer moves with no button down after the application released the host's capture. A lost native capture ends it at once, and
// a deactivated window, which keeps its capture, goes on with it. No route drops the tab.
void TestTabControlDragEndsWhenItsLeftReleaseIsLost()
{
    using namespace DxUi;
    struct Route
    {
        const char* what = "";
        void (*run)(TabCaptureScene&, D2D1_POINT_2F);
        bool endsAtOnce = true; // before any later move
    };
    static constexpr Route kRoutes[]{
        {"a right click",
         [](TabCaptureScene& s, D2D1_POINT_2F at)
    {
        SendTabPointer(s.window, WM_RBUTTONDOWN, MK_RBUTTON, at);
        SendTabPointer(s.window, WM_RBUTTONUP, 0u, at);
    }},
        {"the host's capture released", [](TabCaptureScene& s, D2D1_POINT_2F) { s.window.Host().ReleaseMouseCapture(); }, false},
        {"the native capture released", [](TabCaptureScene&, D2D1_POINT_2F) { static_cast<void>(ReleaseCapture()); }},
    };
    std::string failed;
    for (const Route& route : kRoutes)
    {
        TabCaptureScene scene;
        scene.tabs->SetFocusable(false); // a press that takes no focus on its window
        const auto shownFirst = [&] { return scene.tabs->DebugGetTabRect(0u).left < scene.tabs->DebugGetTabRect(1u).left; };
        SendTabPointer(scene.window, WM_LBUTTONDOWN, MK_LBUTTON, scene.At(0u));
        const D2D1_POINT_2F past = scene.At(1u, 4.0f);
        const D2D1_POINT_2F last = scene.At(3u, 4.0f);
        SendTabPointer(scene.window, WM_MOUSEMOVE, MK_LBUTTON, past);
        Require(! shownFirst() && GetCapture() == scene.window.Hwnd(), "lost left release: the drag shows its preview and holds the capture");
        route.run(scene, past);
        const bool ended = shownFirst();
        SendTabPointer(scene.window, WM_MOUSEMOVE, 0u, last);
        if (ended != route.endsAtOnce || ! shownFirst() || GetCapture() == scene.window.Hwnd() || scene.window.Host().GetCapturedControl() ||
            ! scene.moves.empty() || scene.Model() != L"Alpha,Bravo,Charlie,Delta")
            failed.append(failed.empty() ? "" : "; ").append(route.what);
    }
    const bool passed = failed.empty();
    failed.insert(0u, "lost left release: a tab drag goes on without its button and its capture after ");
    Require(passed, failed.c_str());

    TabCaptureScene inactive;
    inactive.tabs->SetFocusable(false);
    SendTabPointer(inactive.window, WM_LBUTTONDOWN, MK_LBUTTON, inactive.At(0u));
    const D2D1_POINT_2F past = inactive.At(1u, 4.0f);
    SendTabPointer(inactive.window, WM_MOUSEMOVE, MK_LBUTTON, past);
    static_cast<void>(SendMessageW(inactive.window.Hwnd(), WM_ACTIVATE, WA_INACTIVE, 0));
    Require(GetCapture() == inactive.window.Hwnd() && inactive.window.Host().GetCapturedControl() == inactive.tabs,
            "lost left release: a deactivated window keeps the drag's capture");
    SendTabPointer(inactive.window, WM_LBUTTONUP, 0u, past);
    Require(inactive.moves == std::vector<std::pair<size_t, size_t>>{{0u, 1u}}, "lost left release: its left release still drops the tab once");
}

// A press whose selection callback hides the pressed tab, or disables the TabControl, holds nothing: no move starts a drag, and the
// release moves, selects and calls nothing.
void TestTabControlPressStartsNoGestureOnATabItsCallbackHid()
{
    using namespace DxUi;
    std::string failed;
    for (const bool reordering : {true, false})
    {
        for (const bool disable : {false, true})
        {
            TabDragFixture fixture;
            fixture.tabs->SetTabReorderingEnabled(reordering);
            size_t selections = 0u;
            fixture.tabs->SetOnSelectionChanged([&](size_t index)
            {
                if (++selections > 1u)
                    return;
                if (disable)
                    fixture.tabs->SetEnabled(false);
                else
                    fixture.tabs->SetTabVisible(index, false);
            });
            const bool handled   = fixture.tabs->OnMouseDown(fixture.host, fixture.At(fixture.Mid(1u)), false, 0u);
            const bool captured  = fixture.host.GetCapturedControl() != nullptr;
            const size_t atPress = selections;
            const auto selected  = fixture.tabs->GetSelectedIndex();
            static_cast<void>(fixture.tabs->OnMouseMove(fixture.host, fixture.At(fixture.Mid(1u) + 7.0f), MK_LBUTTON));
            static_cast<void>(fixture.tabs->OnMouseMove(fixture.host, fixture.At(fixture.Mid(3u) + 4.0f), MK_LBUTTON));
            static_cast<void>(fixture.tabs->OnMouseUp(fixture.host, fixture.At(fixture.Mid(3u) + 4.0f), false, 0u));
            if (! handled || captured || selections != atPress || fixture.tabs->GetSelectedIndex() != selected || ! fixture.moves.empty() ||
                fixture.Model() != L"Alpha,Bravo,Charlie,Delta")
                failed.append(std::format("{}{}, reordering {}: captured {}, {} moves",
                                          failed.empty() ? "" : "; ",
                                          disable ? "disabled" : "hidden",
                                          reordering,
                                          captured,
                                          fixture.moves.size()));
        }
    }
    if (! failed.empty())
        std::cout << "  tab press, its callback: " << failed << '\n';
    Require(failed.empty(), "tab press: no gesture starts on a tab the press's callback hid or disabled");
}

// Another window of the thread holds the capture when a press takes it: that window is told at once (WM_CAPTURECHANGED), where the
// application may do anything.
struct TabPressCaptureScene final
{
    TabCaptureScene scene;
    AttachedHostWindow other{DxUi::WindowHost::PresentationMode::HwndSwapChain, true};
    DxUi::WindowHost live;                             // another host, for a control the application moves
    std::function<void(TabPressCaptureScene&)> onLost; // run once, inside the message
    std::wstring closed;
    bool told = false;

    explicit TabPressCaptureScene(bool reordering = true)
    {
        scene.tabs->SetFocusable(false); // a press that takes no focus on its window
        EqualClosableTabs(*scene.tabs, reordering, closed);
        other.SetMessageObserver(
            [](void* context, UINT message, WPARAM, LPARAM)
        {
            auto& self = *static_cast<TabPressCaptureScene*>(context);
            if (message == WM_CAPTURECHANGED)
            {
                if (const auto run = std::exchange(self.onLost, nullptr))
                {
                    self.told = true;
                    run(self);
                }
            }
            return false;
        },
            this);
    }
    TabPressCaptureScene(const TabPressCaptureScene&)            = delete;
    TabPressCaptureScene& operator=(const TabPressCaptureScene&) = delete;
    TabPressCaptureScene(TabPressCaptureScene&&)                 = delete;
    TabPressCaptureScene& operator=(TabPressCaptureScene&&)      = delete;
    ~TabPressCaptureScene()
    {
        other.SetMessageObserver(nullptr, nullptr);
        if (GetCapture() == other.Hwnd())
            ReleaseCapture();
    }
    // Presses the third tab while the other window holds the capture: by a message to the window, or straight on the control.
    void Press(bool closeButton, std::function<void(TabPressCaptureScene&)> change, bool direct = false)
    {
        SetCapture(other.Hwnd());
        Require(GetCapture() == other.Hwnd(), "tab press capture: the other window holds the capture");
        onLost                 = std::move(change);
        const D2D1_POINT_2F at = HeldPressPoint(*scene.tabs, 2u, closeButton);
        if (direct)
            static_cast<void>(scene.tabs->OnMouseDown(scene.window.Host(), at, false, 0u));
        else
            SendTabPointer(scene.window, WM_LBUTTONDOWN, MK_LBUTTON, at);
        Require(told, "tab press capture: the other window is told as the press takes the capture");
    }
};

void TestTabControlPressReadsTheTabsAfterItsCapture()
{
    using namespace DxUi;
    using Change = void (*)(TabPressCaptureScene&);
    struct End
    {
        const char* what = "";
        Change change    = nullptr;
        Change undo      = nullptr; // makes the pressed tab reachable again, where the application can
    };
    static constexpr End kEnds[]{
        {"the pressed tab hidden",
         [](TabPressCaptureScene& s) { s.scene.tabs->SetTabVisible(2u, false); },
         [](TabPressCaptureScene& s) { s.scene.tabs->SetTabVisible(2u, true); }},
        {"the pressed tab removed", [](TabPressCaptureScene& s) { s.scene.tabs->RemoveTab(2u); }},
        {"every tab removed", [](TabPressCaptureScene& s) { s.scene.tabs->ClearChildren(); }},
        {"the control disabled",
         [](TabPressCaptureScene& s) { s.scene.tabs->SetEnabled(false); },
         [](TabPressCaptureScene& s) { s.scene.tabs->SetEnabled(true); }},
        {"its parent hidden",
         [](TabPressCaptureScene& s) { s.scene.window.Host().GetRoot()->SetVisible(false); },
         [](TabPressCaptureScene& s) { s.scene.window.Host().GetRoot()->SetVisible(true); }},
        {"the capture taken back", [](TabPressCaptureScene& s) { SetCapture(s.other.Hwnd()); }, [](TabPressCaptureScene&) { ReleaseCapture(); }},
        {"the control moved to another host",
         [](TabPressCaptureScene& s) { s.live.SetRoot(static_cast<Panel*>(s.scene.window.Host().GetRoot())->TakeChild(0u)); }},
    };
    enum class Gesture
    {
        CloseButton,
        CloseButtonOverflowing, // more tabs than the strip shows, with its scroll buttons
        Tab,
        Drag,
    };
    static constexpr std::pair<const char*, Gesture> kGestures[]{{"close button", Gesture::CloseButton},
                                                                 {"close button, overflowing", Gesture::CloseButtonOverflowing},
                                                                 {"tab", Gesture::Tab},
                                                                 {"tab that can be dragged", Gesture::Drag}};
    std::string failed;
    const auto fail = [&](const char* what, const char* gesture)
    { failed.append(failed.empty() ? "" : "; ").append(what).append(" (").append(gesture).append(")"); };
    for (const auto& [name, gesture] : kGestures)
    {
        const bool closeButton = gesture == Gesture::CloseButton || gesture == Gesture::CloseButtonOverflowing;
        for (const End& end : kEnds)
        {
            TabPressCaptureScene press(gesture != Gesture::Tab);
            TabCaptureScene& scene = press.scene;
            if (gesture == Gesture::CloseButtonOverflowing)
            {
                scene.tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 100.0f));
                scene.tabs->SetSelectedIndex(0u);
                scene.tabs->SetSelectedIndex(2u); // scrolls the strip to it
                Require(scene.tabs->DebugGetTabRect(0u).left < 0.0f, "tab press capture: the strip overflows and is scrolled");
            }
            // Straight to the control: a window captures for itself any press a control handled, which would hide a capture the
            // control kept. The control asks its capture with the gesture, so none is held where no gesture started.
            press.Press(closeButton, end.change, true);
            const bool held = scene.window.Host().GetCapturedControl() || GetCapture() == scene.window.Hwnd();
            if (end.undo)
                end.undo(press);
            // The pressed tab is reachable again: a gesture that started would act at this release over it.
            const std::wstring model = scene.Model();
            scene.tabs->SetSelectedIndex(closeButton ? 2u : 0u); // close buttons show on the selected tab
            const auto selected = scene.tabs->GetSelectedIndex();
            ControlHost& host   = press.live.GetRoot() == scene.tabs ? press.live : scene.window.Host();
            D2D1_POINT_2F over  = D2D1::Point2F(20.0f, 14.0f);
            if (scene.tabs->GetTabCount() > 2u)
                over = HeldPressPoint(*scene.tabs, 2u, closeButton);
            if (gesture == Gesture::Drag)
            {
                for (const float x : {200.0f, 260.0f, 20.0f})
                    static_cast<void>(scene.tabs->OnMouseMove(host, D2D1::Point2F(x, 14.0f), MK_LBUTTON));
                over = D2D1::Point2F(20.0f, 14.0f);
            }
            static_cast<void>(scene.tabs->OnMouseUp(host, over, false, 0u));
            const bool acted = ! press.closed.empty() || ! scene.moves.empty() || scene.Model() != model ||
                               (gesture == Gesture::Tab && scene.tabs->GetSelectedIndex() != selected);
            if (held || acted)
            {
                std::cout << "  tab press, " << end.what << " (" << name << "): held " << held << ", acted " << acted << '\n';
                fail(end.what, name);
            }
        }
    }
    for (const bool closeButton : {true, false})
    {
        // A tab before the pressed one goes: the gesture is the pressed tab's, at its new index.
        TabPressCaptureScene press;
        press.Press(closeButton, [](TabPressCaptureScene& s) { s.scene.tabs->RemoveTab(0u); });
        TabCaptureScene& scene = press.scene;
        const bool held        = scene.window.Host().GetCapturedControl() == scene.tabs && GetCapture() == scene.window.Hwnd();
        if (closeButton)
        {
            SendTabPointer(scene.window, WM_LBUTTONUP, 0u, HeldPressPoint(*scene.tabs, 1u, true));
            if (! held || press.closed != L"Tab 3" || scene.Model() != L"Tab 2,Tab 4")
                fail("a tab before it removed", "close button");
        }
        else
        {
            const D2D1_POINT_2F first = scene.At(0u, -4.0f);
            SendTabPointer(scene.window, WM_MOUSEMOVE, MK_LBUTTON, first);
            SendTabPointer(scene.window, WM_LBUTTONUP, 0u, first);
            if (! held || scene.Model() != L"Tab 3,Tab 2,Tab 4" || scene.moves != std::vector<std::pair<size_t, size_t>>{{1u, 0u}})
                fail("a tab before it removed", "tab");
        }
    }
    if (! failed.empty())
        std::cout << "  tab press, its capture: " << failed << '\n';
    Require(failed.empty(), "tab press: the tabs are read again once the press has taken the capture");
}

// The same with an application that destroys the TabControl there, or hides the pressed tab there and destroys the TabControl when
// its own window is told that the press lets its capture go. What it proves is seen under the sanitizer: no use after free.
void TestTabControlPressLetsTheApplicationRetireTheTabsAsItCaptures()
{
    for (const bool closeButton : {true, false})
    {
        for (const bool asItReleases : {false, true})
        {
            TabPressCaptureScene press;
            std::cout << "tab press capture (" << (closeButton ? "close button" : "tab") << (asItReleases ? ", released" : "") << "): " << std::flush;
            if (asItReleases)
                press.Press(closeButton,
                            [](TabPressCaptureScene& s)
                {
                    s.scene.onCaptureChanged = [](TabCaptureScene& scene) { scene.Retire(); };
                    s.scene.tabs->SetTabVisible(2u, false);
                });
            else
                press.Press(closeButton, [](TabPressCaptureScene& s) { s.scene.Retire(); });
            std::cout << "retired " << ! press.scene.tabs << '\n';
            Require(! press.scene.tabs && press.closed.empty(), "tab press capture: the application retires the TabControl as the press captures");
        }
    }
}

// A window that calls ReleaseCapture as it is told that it lost the capture lets go of the press's new one: the click does nothing,
// and the next one, which takes the capture from no window, closes the tab.
void TestTabControlPressIsLostToAWindowThatReleasesTheCaptureItLost()
{
    TabPressCaptureScene press;
    TabCaptureScene& scene   = press.scene;
    const D2D1_POINT_2F over = HeldPressPoint(*scene.tabs, 2u, true);
    press.Press(true, [](TabPressCaptureScene&) { ReleaseCapture(); });
    SendTabPointer(scene.window, WM_LBUTTONUP, 0u, over);
    Require(press.closed.empty() && ! scene.window.Host().GetCapturedControl() && GetCapture() != scene.window.Hwnd(),
            "tab press capture: a press whose capture another window released does nothing");
    SendTabPointer(scene.window, WM_LBUTTONDOWN, MK_LBUTTON, over);
    SendTabPointer(scene.window, WM_LBUTTONUP, 0u, over);
    Require(press.closed == L"Tab 3", "tab press capture: the next click closes the tab");
}

// The application disables or hides the TabControl in the focus callback of a press on a close button, and undoes it before the release:
// the press ends in the callback with its capture, and nothing closes. A window would end it only at its next message; an embedded host
// not at all (TestTabReorderGlideClosePressEndsWhenItsFocusCallbackHidesTheTab).
void TestTabControlClosePressEndsWhenItsFocusCallbackHidesTheTabs()
{
    for (const bool disable : {true, false})
    {
        TabCaptureScene scene;
        std::wstring closed;
        EqualClosableTabs(*scene.tabs, true, closed);
        const auto reach = [&](bool reachable) { disable ? scene.tabs->SetEnabled(reachable) : scene.tabs->SetVisible(reachable); };
        bool changed     = false;
        scene.window.Host().SetOnFocusChanged([&](DxUi::Control*)
        {
            if (! std::exchange(changed, true))
                reach(false);
        });
        const D2D1_POINT_2F over = HeldPressPoint(*scene.tabs, 2u, true);
        static_cast<void>(scene.tabs->OnMouseDown(scene.window.Host(), over, false, 0u)); // no message: the window takes no focus
        scene.window.Host().SetOnFocusChanged({});
        const bool held = scene.window.Host().GetCapturedControl() || GetCapture() == scene.window.Hwnd();
        SendTabPointer(scene.window, WM_MOUSEMOVE, MK_LBUTTON, over);
        reach(true);
        SendTabPointer(scene.window, WM_LBUTTONUP, 0u, over);
        Require(changed && ! held && closed.empty(), "tab close press: it ends when its focus callback disables or hides the control");
    }
}

// The application disables or hides the TabControl, or the control that contains it, while its window is told that the release let
// the capture go (WM_CAPTURECHANGED): the release closes, selects and drops nothing.
void TestTabControlReleaseDoesNothingOnceItsCaptureMessageHidTheTabs()
{
    using namespace DxUi;
    static constexpr std::pair<const char*, void (*)(TabCaptureScene&)> kChanges[]{
        {"disabled", [](TabCaptureScene& s) { s.tabs->SetEnabled(false); }},
        {"hidden", [](TabCaptureScene& s) { s.tabs->SetVisible(false); }},
        {"its parent disabled", [](TabCaptureScene& s) { s.window.Host().GetRoot()->SetEnabled(false); }},
        {"its parent hidden", [](TabCaptureScene& s) { s.window.Host().GetRoot()->SetVisible(false); }},
    };
    static constexpr std::pair<const char*, int> kGestures[]{{"close button", 0}, {"tab", 1}, {"tab that can be dragged", 2}, {"drag", 3}};
    std::string failed;
    for (const auto& [what, change] : kChanges)
    {
        for (const auto& [gesture, kind] : kGestures)
        {
            TabCaptureScene scene;
            std::wstring closed;
            size_t selections = 0u;
            scene.tabs->SetFocusable(false); // a press that takes no focus on its window
            EqualClosableTabs(*scene.tabs, kind >= 2, closed);
            const std::wstring model = scene.Model();
            D2D1_POINT_2F over       = HeldPressPoint(*scene.tabs, 2u, kind == 0);
            SendTabPointer(scene.window, WM_LBUTTONDOWN, MK_LBUTTON, over);
            if (kind == 3)
            {
                over = scene.At(0u, -4.0f);
                SendTabPointer(scene.window, WM_MOUSEMOVE, MK_LBUTTON, over);
            }
            else if (kind != 0)
            {
                scene.tabs->SetSelectedIndex(0u); // so that a release that selects the pressed tab is seen
            }
            Require(GetCapture() == scene.window.Hwnd(), "release: the press holds the capture");
            scene.tabs->SetOnSelectionChanged([&](size_t) { ++selections; });
            const auto selected    = scene.tabs->GetSelectedIndex();
            scene.onCaptureChanged = change;
            SendTabPointer(scene.window, WM_LBUTTONUP, 0u, over);
            // At rest again: every tab where the model's order puts it.
            const bool inOrder = scene.tabs->DebugGetTabRect(0u).left <= scene.tabs->DebugGetTabRect(2u).left;
            if (scene.onCaptureChanged || ! closed.empty() || selections != 0u || scene.tabs->GetSelectedIndex() != selected || ! scene.moves.empty() ||
                scene.Model() != model || ! inOrder)
                failed.append(failed.empty() ? "" : "; ").append(what).append(", ").append(gesture);
        }
    }
    if (! failed.empty())
        std::cout << "  tab release, its capture message: " << failed << '\n';
    Require(failed.empty(), "tab release: nothing happens once the capture message disabled or hid the control");
}

// The application moves the TabControl to another host while a tab closes, and destroys the host it left: the close goes on
// without it. What it proves is seen under the sanitizer: no use after free.
void TestTabControlCloseAsksNothingOfAHostTheControlLeft()
{
    using namespace DxUi;
    static constexpr const char* kWhere[]{"the request, refused", "the request, agreed", "the closed callback"};
    for (size_t where = 0u; where < std::size(kWhere); ++where)
    {
        auto left = std::make_unique<WindowHost>();
        WindowHost other;
        auto root              = std::make_unique<Panel>();
        TabControl* const tabs = root->AddChild<TabControl>();
        tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 180.0f));
        for (const wchar_t* title : {L"Alpha", L"Bravo", L"Charlie"})
            tabs->AddTab<Panel>(title);
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 180.0f));
        left->SetRoot(std::move(root));
        tabs->SetTabClosable(0u, true);
        const auto leave = [&]
        {
            other.SetRoot(static_cast<Panel*>(left->GetRoot())->TakeChild(0u));
            left.reset();
        };
        tabs->SetOnTabCloseRequested([&](size_t)
        {
            if (where < 2u)
                leave();
            return where == 0u;
        });
        size_t closed = 0u;
        tabs->SetOnTabClosed([&](size_t)
        {
            ++closed;
            if (where == 2u)
                leave();
        });
        const D2D1_POINT_2F over = HeldPressPoint(*tabs, 0u, true);
        ControlHost& host        = *left;
        std::cout << "tab close (" << kWhere[where] << "): " << std::flush;
        Require(tabs->OnMouseDown(host, over, false, 0u), "tab close: the press is handled");
        static_cast<void>(tabs->OnMouseUp(host, over, false, 0u));
        std::cout << "left " << ! left << ", closed " << closed << '\n';
        Require(! left && closed == (where == 0u ? 0u : 1u) && tabs->GetTabCount() == (where == 0u ? 3u : 2u) && other.GetRoot() == tabs,
                "tab close: the close goes on without the host the control left");
        other.SetRoot({});
    }
}

// The application changes the tabs, not the control, while its window is told that the release let the capture go
// (WM_CAPTURECHANGED): the release acts on the pressed tab where it is still under the pointer, or on nothing.
void TestTabControlReleaseReadsTheTabsAfterItsCaptureMessage()
{
    using namespace DxUi;
    struct Case
    {
        const char* what = "";
        size_t removed   = 0u;
        bool stays       = false; // the pressed tab stays under the pointer
    };
    static constexpr Case kCases[]{{"the pressed tab removed", 2u, false}, {"a tab before it removed", 0u, false}, {"a tab after it removed", 3u, true}};
    std::string failed;
    for (const Case& at : kCases)
    {
        for (const bool closeButton : {true, false})
        {
            TabCaptureScene scene;
            std::wstring closed;
            std::wstring selected;
            scene.tabs->SetFocusable(false); // a press that takes no focus on its window
            EqualClosableTabs(*scene.tabs, false, closed);
            const D2D1_POINT_2F over = HeldPressPoint(*scene.tabs, 2u, closeButton);
            SendTabPointer(scene.window, WM_LBUTTONDOWN, MK_LBUTTON, over);
            scene.onCaptureChanged = [&](TabCaptureScene& s)
            {
                s.tabs->RemoveTab(at.removed);
                // Selected again, so that the close buttons stay and a release that selects a tab is seen.
                s.tabs->SetSelectedIndex(closeButton ? 2u : 0u);
                s.tabs->SetOnSelectionChanged([&](size_t index) { selected = s.tabs->GetTabTitle(index); });
            };
            SendTabPointer(scene.window, WM_LBUTTONUP, 0u, over);
            const std::wstring_view expected = at.stays ? L"Tab 3" : L"";
            if (scene.onCaptureChanged || (closeButton ? closed : selected) != expected || (closeButton ? false : ! closed.empty()))
                failed.append(failed.empty() ? "" : "; ").append(at.what).append(closeButton ? " (close button)" : " (tab)");
        }
    }
    if (! failed.empty())
        std::cout << "  tab release, tabs changed: " << failed << '\n';
    Require(failed.empty(), "tab release: the tabs are read again after the capture message");
}

#if defined(_DEBUG)
// C++ heap allocations on this thread while counting (Debug CRT), as the video memory tests count them.
thread_local uint64_t tabDragAllocations  = 0u;
thread_local bool tabDragCountAllocations = false;
int CountTabDragAllocation(int type, void*, size_t, int, long, const unsigned char*, int) noexcept
{
    if (tabDragCountAllocations && (type == _HOOK_ALLOC || type == _HOOK_REALLOC))
        ++tabDragAllocations;
    return TRUE;
}
#pragma warning(push)
#pragma warning(disable : 5039) // the hook never throws; the CRT's typedef cannot say so
_CRT_ALLOC_HOOK InstallTabDragAllocationHook(_CRT_ALLOC_HOOK hook) noexcept
{
    return _CrtSetAllocHook(hook);
}
#pragma warning(pop)
#endif

// W5.9: during an active drag no hover highlight follows the pointer, no tooltip is scheduled, and a pointer move allocates
// nothing.
void TestTabControlDragFramesAreQuiet()
{
    TabDragFixture fixture;
    auto* const tabs = fixture.tabs;
    for (size_t index = 0u; index < tabs->GetTabCount(); ++index)
    {
        tabs->SetTabClosable(index, true); // an unselected tab shows its close button only while hovered
        tabs->SetTabTooltip(index, L"A tab's help");
    }
    for (size_t index = 0u; index < tabs->GetTabCount(); ++index)
        fixture.rest[index] = tabs->DebugGetTabRect(index);
    Require(tabs->OnMouseMove(fixture.host, fixture.At(fixture.Mid(3u)), 0u) && tabs->DebugIsCloseButtonVisible(3u) &&
                ! fixture.host.DebugGetPendingTooltipText().empty(),
            "W5.9: without a drag the hovered tab shows its close button and schedules its tooltip");
    fixture.Start(0u);
    static_cast<void>(fixture.host.ClearTooltip());
#if defined(_DEBUG)
    const _CRT_ALLOC_HOOK previous = InstallTabDragAllocationHook(&CountTabDragAllocation);
    tabDragAllocations             = 0u;
    tabDragCountAllocations        = true;
#endif
    for (const float x : {fixture.Mid(0u) + 12.0f, fixture.Mid(2u) - 10.0f, fixture.Mid(3u) - 10.0f, fixture.Mid(3u) - 9.0f})
        Require(tabs->OnMouseMove(fixture.host, fixture.At(x), 0u), "W5.9: the drag move is handled");
#if defined(_DEBUG)
    tabDragCountAllocations = false;
    static_cast<void>(InstallTabDragAllocationHook(previous));
    Require(tabDragAllocations == 0u, "W5.9: a pointer move of an active drag allocates nothing");
#endif
    Require(fixture.host.DebugGetPendingTooltipText().empty(), "W5.9: an active drag schedules no tooltip");
    for (size_t index = 1u; index < tabs->GetTabCount(); ++index)
        Require(! tabs->DebugIsCloseButtonVisible(index), "W5.9: during an active drag no hover highlight follows the pointer");
    static_cast<void>(tabs->OnMouseUp(fixture.host, fixture.At(fixture.Mid(0u)), false, 0u));
}

// W5.9: while the pointer rests within 24 DIP of the strip viewport's edge (or over an overflow button), the control's Tick
// scrolls an overflowing strip toward that edge, at most 600 DIP per second, until its end; the slot follows the tabs moving
// under the pointer, nothing jumps before the drop, and right-to-left is mirrored.
void TestTabControlDragAutoScrollsAnOverflowingStrip()
{
    for (const bool rtl : {false, true})
    {
        TabDragFixture fixture(rtl ? DxUi::FlowDirection::RightToLeft : DxUi::FlowDirection::LeftToRight, 220.0f);
        auto* const tabs = fixture.tabs;
        Require(tabs->DebugHasOverflowButtons() && tabs->DebugGetHeaderScrollOffsetDip() == 0.0f, "W5.9: the narrow strip overflows, scrolled to its start");
        fixture.Start(0u);
        const D2D1_RECT_F forward = tabs->DebugGetForwardButtonRect();
        // 6 DIP inside the viewport from its end edge (the viewport ends 4 DIP before the forward button).
        const float x = rtl ? forward.right + 6.0f : forward.left - 6.0f;
        Require(tabs->OnMouseMove(fixture.host, fixture.At(x), 0u), "W5.9: the move into the edge zone is handled");
        Require(tabs->DebugGetHeaderScrollOffsetDip() == 0.0f, "W5.9: the strip does not jump before the drop");
        uint64_t now  = 10'000u;
        float offset  = 0.0f;
        bool advanced = false;
        size_t frames = 0u;
        for (; frames < 400u; ++frames)
        {
            now += 16u;
            const bool more   = tabs->Tick(fixture.host, now);
            const float shown = tabs->DebugGetHeaderScrollOffsetDip();
            Require(shown >= offset && shown - offset <= 600.0f * 0.016f + 1e-3f,
                    "W5.9: the strip scrolls toward the edge, never faster than 600 DIP per second");
            advanced = advanced || shown > offset;
            offset   = shown;
            if (! more)
                break;
        }
        Require(advanced && frames < 400u, "W5.9: the strip scrolls over ticks, then stops at its end");
        Require(offset > 1.0f && ! tabs->Tick(fixture.host, now + 16u) && tabs->DebugGetHeaderScrollOffsetDip() == offset, "W5.9: at its end the strip stays");
        Require(fixture.moves.empty() && fixture.Model() == L"Alpha,Bravo,Charlie,Delta", "W5.9: the auto-scroll changes no order before the drop");
        Require(fixture.Shown() == L"Bravo,Charlie,Delta,Alpha", "W5.9: the slot follows the tabs moving under the pointer");
        static_cast<void>(tabs->OnMouseUp(fixture.host, fixture.At(x), false, 0u));
        Require(fixture.moves == std::vector<std::pair<size_t, size_t>>{{0u, 3u}}, "W5.9: the drop lands the tab in the slot the auto-scroll reached");
    }
}

// W5.9: the slot skips hidden tabs, and in right-to-left the midpoint comparison is mirrored.
void TestTabControlDragSlotSkipsHiddenTabsAndMirrorsRightToLeft()
{
    {
        TabDragFixture fixture(DxUi::FlowDirection::LeftToRight, 640.0f, 1u);
        fixture.Start(0u);
        Require(fixture.tabs->OnMouseMove(fixture.host, fixture.At(fixture.Mid(2u) + 2.0f), 0u), "W5.9: the drag move is handled");
        Require(fixture.moves.empty() && fixture.Model() == L"Alpha,Bravo,Charlie,Delta", "W5.9: with a hidden tab the model does not change before the drop");
        Require(fixture.Shown() == L"Charlie,Alpha,Delta", "W5.9: the slot passes Charlie and skips the hidden Bravo");
    }
    {
        TabDragFixture fixture(DxUi::FlowDirection::RightToLeft);
        Require(fixture.rest[1].right <= fixture.rest[0].left, "W5.9: in right-to-left the second tab lies left of the first");
        fixture.Start(0u);
        Require(fixture.tabs->OnMouseMove(fixture.host, fixture.At(fixture.Mid(2u) - 2.0f), 0u), "W5.9: the leftward drag move is handled");
        Require(fixture.moves.empty() && fixture.Model() == L"Alpha,Bravo,Charlie,Delta", "W5.9: right-to-left: the model does not change before the drop");
        Require(fixture.Shown() == L"Bravo,Charlie,Alpha,Delta", "W5.9: right-to-left: a leftward move passes the later tabs");
        Require(fixture.tabs->OnMouseMove(fixture.host, fixture.At(fixture.Mid(2u) - 1.0f), 0u) && fixture.Shown() == L"Bravo,Charlie,Alpha,Delta",
                "W5.9: right-to-left: a pointer resting near the midpoint never flips the slot");
    }
}

void TestToggleMouseActivationOnlyFiresToggledCallbackWithUpdatedState()
{
    using namespace DxUi;

    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* toggle = root->AddChild<Toggle>(L"Compare subdirectories");
    toggle->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 40.0f));

    size_t clickCount    = 0u;
    size_t toggledCount  = 0u;
    bool callbackChecked = false;
    toggle->SetOnClick([&clickCount] { ++clickCount; });
    toggle->SetOnToggled([&](bool checked)
    {
        ++toggledCount;
        callbackChecked = checked;
    });

    host.SetRoot(std::move(root));

    Require(toggle->OnMouseDown(host, D2D1::Point2F(32.0f, 20.0f), false, 0), "toggle handles mouse-down before activation");
    Require(toggle->OnMouseUp(host, D2D1::Point2F(32.0f, 20.0f), false, 0), "toggle handles mouse-up activation");
    Require(toggle->IsChecked(), "toggle activation updates checked state");
    Require(toggledCount == 1u, "toggle activation fires one toggled callback");
    Require(callbackChecked, "toggle callback observes the updated checked state");
    Require(clickCount == 0u, "toggle activation no longer double-fires the button click callback");
}

void TestToggleMouseActivationCanReplaceRootSafely()
{
    using namespace DxUi;

    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* toggle = root->AddChild<Toggle>(L"Compare subdirectories");
    toggle->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 40.0f));

    bool toggled = false;
    toggle->SetOnToggled([&](bool)
    {
        toggled = true;
        host.SetRoot(std::make_unique<Panel>());
    });

    host.SetRoot(std::move(root));

    Require(toggle->OnMouseDown(host, D2D1::Point2F(32.0f, 20.0f), false, 0), "toggle handles mouse-down before root replacement");
    Require(toggle->OnMouseUp(host, D2D1::Point2F(32.0f, 20.0f), false, 0), "toggle survives root replacement during mouse-up activation");
    Require(toggled, "toggle callback ran before replacing the root");
    Require(host.GetRoot() != nullptr, "toggle callback can replace the host root safely");
}

void TestMenuBarActivationCanReplaceRootSafely()
{
    using namespace DxUi;

    WindowHost host;
    auto root     = std::make_unique<Panel>();
    auto* menuBar = root->AddChild<MenuBar>();
    menuBar->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 32.0f));
    menuBar->SetItems({MenuBarItem{.text = L"File", .mnemonic = L'F', .enabled = true}});

    bool callbackInvoked = false;
    menuBar->SetOnOpenItem([&](size_t, POINT, bool)
    {
        callbackInvoked = true;
        host.SetRoot(std::make_unique<Panel>());
    });

    host.SetRoot(std::move(root));
    const bool activated = menuBar->ActivateItem(host, 0u, false);

    Require(activated, "MenuBar reports the item activation that replaced its host root");
    Require(callbackInvoked, "MenuBar open callback runs before replacing the host root");
    Require(host.GetRoot() != nullptr, "MenuBar callback can replace the host root without post-callback access");
}

void TestColorSwatchStoresConfiguredArgbAndEmptyState()
{
    using namespace DxUi;

    ColorSwatch swatch;
    Require(! swatch.GetSwatchValue().has_value(), "color swatch starts without a configured color");

    swatch.SetSwatchValue(0x8044AA33u);
    Require(swatch.GetSwatchValue().has_value(), "color swatch stores an assigned color");
    Require(swatch.GetSwatchValue().value() == 0x8044AA33u, "color swatch preserves the assigned ARGB value");

    swatch.SetSwatchValue(std::nullopt);
    Require(! swatch.GetSwatchValue().has_value(), "color swatch clears back to the empty state");
}

[[nodiscard]] bool ComboItemsContainValue(const DxUi::ComboBox& combo, std::wstring_view value) noexcept
{
    for (const DxUi::ComboBox::Item& item : combo.GetItems())
    {
        if (item.value == value)
        {
            return true;
        }
    }
    return false;
}

void TestTagPickerWrapsBadgesInsideInputFrame()
{
    using namespace DxUi;

    WindowHost host;
    auto root         = std::make_unique<Panel>();
    auto* rootPanel   = root.get();
    auto* tagPicker   = root->AddChild<TagPicker>();
    const float width = 220.0f;
    tagPicker->SetOptions(L"All owners", {L"RedSalamander", L"RedSalamanderMonitor", L"FlipSequentialDiscard", L"ViewerText"});
    tagPicker->SetSelectedValues({L"RedSalamander", L"RedSalamanderMonitor", L"FlipSequentialDiscard"});
    host.SetRoot(std::move(root));
    rootPanel->SetBounds(D2D1::RectF(0.0f, 0.0f, width, 160.0f));

    const float preferredHeight = tagPicker->GetPreferredHeightDip(width);
    Require(preferredHeight > 32.0f, "tag picker grows taller than one row when selected badges wrap");
    tagPicker->SetBounds(D2D1::RectF(0.0f, 0.0f, width, preferredHeight));

    const D2D1_RECT_F pickerBounds = tagPicker->GetBounds();
    const auto rectInside          = [](const D2D1_RECT_F& inner, const D2D1_RECT_F& outer) noexcept
    { return inner.left >= outer.left && inner.top >= outer.top && inner.right <= outer.right && inner.bottom <= outer.bottom; };

    Require(tagPicker->DebugGetLaidOutDisplayTagCount() == 3u, "tag picker lays out every visible selected badge");
    for (size_t index = 0u; index < tagPicker->DebugGetLaidOutDisplayTagCount(); ++index)
    {
        const D2D1_RECT_F tagRect = tagPicker->DebugGetDisplayTagRect(index);
        RequireRectHasArea(tagRect, "tag picker badge rect has area");
        Require(rectInside(tagRect, pickerBounds), "tag picker badge rect remains inside the input frame");
    }

    const D2D1_RECT_F inputRect = tagPicker->DebugGetInputRect();
    RequireRectHasArea(inputRect, "tag picker embedded input rect has area");
    Require(rectInside(inputRect, pickerBounds), "tag picker embedded input remains inside the input frame");
    Require(inputRect.top > tagPicker->DebugGetDisplayTagRect(0u).top, "tag picker wraps the embedded input to a later row when badges need width");
}

void TestTagPickerClearChildrenCompactsDerivedSlots()
{
    using namespace DxUi;
    TagPicker picker;
    const auto initial = picker.GetChildren().size();
    Require(initial == 1u, "picker begins with its owned combo");
    for (unsigned cycle = 0u; cycle < 8u; ++cycle)
    {
        picker.AddChild<Button>(L"Extra");
        picker.ClearChildren();
        Require(picker.GetChildren().size() == initial && picker.GetChildren().front(), "derived children leave no null or growing slots");
    }
}

void TestTagPickerSuggestionsTrackSelectedBadges()
{
    using namespace DxUi;

    TagPicker picker;
    picker.SetOptions(L"All owners", {L"Alpha", L"Beta", L"Gamma"});
    ComboBox* combo = picker.DebugGetEmbeddedCombo();
    Require(combo != nullptr, "tag picker exposes embedded combo for tests");

    Require(ComboItemsContainValue(*combo, L"All owners"), "tag picker initially offers the all option");
    Require(ComboItemsContainValue(*combo, L"Alpha"), "tag picker initially offers concrete options");

    picker.SetSelectedValues({L"Alpha"});
    Require(! ComboItemsContainValue(*combo, L"All owners"), "tag picker hides all option when a concrete badge is selected");
    Require(! ComboItemsContainValue(*combo, L"Alpha"), "tag picker removes selected badge from suggestions");
    Require(ComboItemsContainValue(*combo, L"Beta"), "tag picker keeps unselected badges in suggestions");

    Require(picker.RemoveDisplayTag(0u), "tag picker removes the selected badge");
    Require(ComboItemsContainValue(*combo, L"All owners"), "tag picker restores all option after the last badge is removed");
    Require(ComboItemsContainValue(*combo, L"Alpha"), "tag picker restores removed badge to suggestions");

    Require(picker.SelectOption(L"All owners"), "tag picker selects all option");
    Require(picker.GetDisplayTagCount() == 1u && picker.GetDisplayTagText(0u) == L"All owners", "tag picker collapses all selected values to all badge");
    Require(! ComboItemsContainValue(*combo, L"All owners"), "tag picker hides all option while all badge is active");
    Require(ComboItemsContainValue(*combo, L"Beta"), "tag picker keeps concrete suggestions available to replace all");

    Require(picker.SelectOption(L"Beta"), "tag picker selects a concrete option while all is active");
    const std::span<const std::wstring> selectedValues = picker.GetSelectedValues();
    Require(selectedValues.size() == 1u && selectedValues[0] == L"Beta", "tag picker replaces all badge with the picked concrete badge");
    Require(picker.GetDisplayTagCount() == 1u && picker.GetDisplayTagText(0u) == L"Beta", "tag picker display shows only the picked concrete badge");
    Require(! ComboItemsContainValue(*combo, L"Beta"), "tag picker removes newly selected concrete badge from suggestions");
    Require(ComboItemsContainValue(*combo, L"Alpha"), "tag picker keeps other concrete badges in suggestions");
}

void TestTagPickerKeyboardNavigationCommitsFilteredSuggestionOnEnter()
{
    using namespace DxUi;

    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* panel  = root.get();
    auto* picker = root->AddChild<TagPicker>();
    picker->SetOptions(L"All languages", {L"Beta", L"Binary", L"Bravo", L"Gamma"});
    picker->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 40.0f));
    ComboBox* combo = picker->DebugGetEmbeddedCombo();
    Require(combo != nullptr, "tag picker exposes embedded combo for keyboard tests");

    host.SetRoot(std::move(root));
    panel->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 80.0f));
    host.SetFocusControl(combo);
    picker->SetInputText(L"B");

    Require(combo->OnKeyDown(host, VK_DOWN, 0), "tag picker down arrow opens filtered suggestions");
    Require(combo->DebugIsPopupOpen(), "tag picker keeps filtered suggestions open after first down arrow");
    Require(picker->GetSelectedValues().empty(), "tag picker does not add a badge when opening suggestions");

    Require(combo->OnKeyDown(host, VK_DOWN, 0), "tag picker down arrow changes highlighted filtered suggestion");
    Require(picker->GetSelectedValues().empty(), "tag picker arrow navigation does not add a badge");

    Require(combo->OnKeyDown(host, VK_RETURN, 0), "tag picker enter commits highlighted filtered suggestion");
    Require(! combo->DebugIsPopupOpen(), "tag picker closes suggestions after enter commits");
    const std::span<const std::wstring> selectedValues = picker->GetSelectedValues();
    Require(selectedValues.size() == 1u && selectedValues[0] == L"Binary", "tag picker enter adds the highlighted filtered badge");
    Require(! ComboItemsContainValue(*combo, L"Binary"), "tag picker removes the keyboard-committed badge from suggestions");
    Require(ComboItemsContainValue(*combo, L"Beta"), "tag picker keeps other matching badges in suggestions");
}

void TestToggleRightClickInvokesContextMenuWithoutChangingState()
{
    using namespace DxUi;

    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* toggle = root->AddChild<Toggle>(L"Ascending");
    toggle->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 40.0f));

    size_t toggledCount = 0u;
    toggle->SetOnToggled([&](bool) { ++toggledCount; });

    RecordingContextMenuInvocation contextMenu;
    toggle->SetOnContextMenu([&](POINT point, bool keyboardInvocation) { contextMenu.Record(point, keyboardInvocation); });

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 56.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_RBUTTONDOWN, 0, MAKELPARAM(180, 20), handled));
    Require(handled, "toggle right-click is handled");
    Require(contextMenu.count == 1u, "toggle right-click invokes one context menu");
    Require(! contextMenu.lastKeyboardInvocation, "toggle right-click reports pointer invocation");
    RequirePointNear(contextMenu.lastPoint, POINT{180, 20}, "toggle right-click uses the hit point as its screen anchor");
    Require(! toggle->IsChecked(), "toggle right-click does not change checked state");
    Require(toggledCount == 0u, "toggle right-click does not fire the toggled callback");
    Require(host.GetFocusControl() == toggle, "toggle right-click moves focus to the toggle");
}

void TestCheckboxRightClickInvokesContextMenuWithoutChangingState()
{
    using namespace DxUi;

    WindowHost host;
    auto root      = std::make_unique<Panel>();
    auto* checkbox = root->AddChild<Checkbox>(L"Selected");
    checkbox->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 32.0f));

    size_t toggledCount = 0u;
    checkbox->SetOnToggled([&](bool) { ++toggledCount; });

    RecordingContextMenuInvocation contextMenu;
    checkbox->SetOnContextMenu([&](POINT point, bool keyboardInvocation) { contextMenu.Record(point, keyboardInvocation); });

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 48.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_RBUTTONDOWN, 0, MAKELPARAM(28, 16), handled));
    Require(handled, "checkbox right-click is handled");
    Require(contextMenu.count == 1u, "checkbox right-click invokes one context menu");
    Require(! contextMenu.lastKeyboardInvocation, "checkbox right-click reports pointer invocation");
    RequirePointNear(contextMenu.lastPoint, POINT{28, 16}, "checkbox right-click uses the hit point as its screen anchor");
    Require(! checkbox->IsChecked(), "checkbox right-click does not change checked state");
    Require(toggledCount == 0u, "checkbox right-click does not fire the toggled callback");
    Require(host.GetFocusControl() == checkbox, "checkbox right-click moves focus to the checkbox");
}

void TestControlContextMenuCallbackCanReplaceItsOwnCallable()
{
    using namespace DxUi;

    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* button = root->AddChild<Button>(L"Context menu");
    std::wstring observed;
    observed.reserve(16u);
    button->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 36.0f));
    host.SetRoot(std::move(root));
    button->SetOnContextMenu([button, &observed, payload = std::make_shared<std::wstring>(L"alive")](POINT, bool)
    {
        button->SetOnContextMenu({});
        observed = *payload;
    });

    Require(button->OnContextMenu(host, true, {}), "Control dispatches its registered context-menu callback");
    Require(observed == L"alive", "the active context-menu callable survives resetting its member");
}

void TestControlAccessibleInvokeCallbackCanDestroyItsOwner()
{
    using namespace DxUi;

    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* button = root->AddChild<Button>(L"Invoke");
    std::wstring observed;
    observed.reserve(16u);
    host.SetRoot(std::move(root));
    button->SetAccessibleInvoke([&host, &observed, payload = std::make_shared<std::wstring>(L"alive")](ControlHost&)
    {
        host.SetRoot({});
        observed = *payload;
    });

    Require(button->InvokeAccessible(host), "Control dispatches its accessible invoke callback");
    Require(! host.GetRoot(), "accessible invoke callback destroys its owning control tree");
    Require(observed == L"alive", "the active invoke callable survives owner destruction");
}

void TestControlAccessibleInvokeResultRetainsMutableStateAndReturnsTheCallbackResult()
{
    using namespace DxUi;

    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* button = root->AddChild<Button>(L"Invoke result");
    host.SetRoot(std::move(root));

    std::vector<size_t> observed;
    button->SetAccessibleInvokeResult([count = size_t{0u}, &observed](ControlHost&) mutable
    {
        observed.push_back(++count);
        return count == 1u ? E_ACCESSDENIED : S_OK;
    });

    Require(button->SupportsAccessibleInvoke(), "the result callback exposes accessible Invoke");
    Require(button->InvokeAccessibleResult(host) == E_ACCESSDENIED, "the accessible callback's failure HRESULT is preserved");
    Require(button->InvokeAccessibleResult(host) == S_OK, "the accessible callback's success HRESULT is preserved");
    Require(observed == std::vector<size_t>{1u, 2u}, "the retained result callback keeps mutable closure state across invocations");
    Require(button->InvokeAccessible(host), "the existing bool invocation API remains a compatible success wrapper");
    Require(DxUiFailureTests::ExpectFatalChild(L"accessible-invoke-allocation"), "callback allocation exception terminates the isolated child");
    Require(DxUiFailureTests::ExpectFatalChild(L"accessible-invoke-runtime"), "callback exception terminates the isolated child");
    button->SetAccessibleInvoke({});
    Require(! button->SupportsAccessibleInvoke() && button->InvokeAccessibleResult(host) == UIA_E_NOTSUPPORTED,
            "clearing the compatible setter removes the canonical result callback");
}

void TestColorSwatchKeyboardCallbackCanDestroyItsOwner()
{
    using namespace DxUi;

    WindowHost host;
    auto root                             = std::make_unique<Panel>();
    auto* swatch                          = root->AddChild<ColorSwatch>(0xFF336699u);
    size_t callbackCount                  = 0u;
    uint64_t invalidationsAfterRetirement = 0u;
    host.SetRoot(std::move(root));
    swatch->SetOnClick([&host, &callbackCount, &invalidationsAfterRetirement]
    {
        ++callbackCount;
        host.SetRoot({});
        invalidationsAfterRetirement = host.DebugGetInvalidateCount();
    });

    const bool handled = swatch->OnKeyDown(host, VK_SPACE, 0u);
    Require(handled && callbackCount == 1u && ! host.GetRoot(), "ColorSwatch consumes keyboard activation when its callback destroys the owner");
    Require(host.DebugGetInvalidateCount() == invalidationsAfterRetirement, "a retired ColorSwatch does not request another repaint after keyboard activation");
}

void TestAccessibleInvokeReplacementCanRetireItsOwnerDuringOldCaptureCleanup()
{
    using namespace DxUi;

    WindowHost host;
    auto root                       = std::make_unique<Panel>();
    auto* button                    = root->AddChild<Button>(L"Replace accessible invoke");
    bool retiredByOldCaptureCleanup = false;
    host.SetRoot(std::move(root));
    button->SetAccessibleInvoke([payload = std::shared_ptr<int>(new int(1),
                                                                [&host, &retiredByOldCaptureCleanup](int* value) noexcept
    {
        delete value;
        retiredByOldCaptureCleanup = true;
        host.SetRoot({});
    })](ControlHost&) { static_cast<void>(*payload); });

    button->SetAccessibleInvoke([](ControlHost&) {});
    Require(retiredByOldCaptureCleanup && ! host.GetRoot(), "releasing the replaced accessible callback's sole payload owner can retire its control tree");
}

void TestPageIndicatorSelectionCallbackCanReplaceItsOwnCallable()
{
    using namespace DxUi;

    WindowHost host;
    auto root       = std::make_unique<Panel>();
    auto* indicator = root->AddChild<PageIndicator>();
    std::wstring observed;
    observed.reserve(16u);
    indicator->SetPageCount(3u);
    host.SetRoot(std::move(root));
    indicator->SetOnSelected([indicator, &observed, payload = std::make_shared<std::wstring>(L"alive")](uint32_t)
    {
        indicator->SetOnSelected({});
        observed = *payload;
    });

    Require(indicator->OnKeyDown(host, VK_RIGHT, 0u), "the next-page key dispatches selection");
    Require(indicator->GetSelectedIndex() == 1u, "selection updates before reporting the selected page");
    Require(observed == L"alive", "the active page-selection callable survives resetting its member");
}

void TestGridCheckboxCellClickTogglesThroughDelegate()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 160.0f));
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));

    CheckboxGridModel model(1u);
    model.SetRows({
        CheckboxGridModel::Row{.label = L"Alpha", .checked = false, .enabled = true},
        CheckboxGridModel::Row{.label = L"Beta", .checked = true, .enabled = true},
    });

    RecordingCheckboxGridDelegate delegate(model);
    grid->SetModel(&model);
    grid->SetDelegate(&delegate);

    const GridCellLayoutMetrics metrics = grid->GetCellLayoutMetrics(host, 0u, 1u);
    const D2D1_POINT_2F checkboxPoint =
        D2D1::Point2F((metrics.checkboxRect.left + metrics.checkboxRect.right) * 0.5f, (metrics.checkboxRect.top + metrics.checkboxRect.bottom) * 0.5f);

    Require(grid->OnMouseDown(host, checkboxPoint, false, 0), "grid checkbox click is handled");
    Require(delegate.toggleCount == 1u, "grid checkbox click notifies one toggle");
    Require(delegate.lastToggleRow == 0u && delegate.lastToggleColumn == 1u, "grid checkbox click targets the checkbox column");
    Require(delegate.lastToggleChecked, "grid checkbox click requests the checked state");
    Require(model.IsChecked(0u), "grid checkbox click updates the model state");
    Require(delegate.selectionChangedCount == 1u, "grid checkbox click also selects the row");
    Require(grid->GetSelectionModel().GetCount() == 1u && grid->GetSelectionModel().IsSelected(1u), "grid checkbox click keeps the hit row selected");
}

void TestDisabledGridCheckboxCellClickSelectsWithoutTogglingAndInvalidates()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));

    CheckboxGridModel model(1u);
    model.SetRows({CheckboxGridModel::Row{.label = L"Disabled", .checked = false, .enabled = false}});

    RecordingCheckboxGridDelegate delegate(model);
    grid->SetModel(&model);
    grid->SetDelegate(&delegate);
    host.SetFocusControl(grid);

    const GridCellLayoutMetrics metrics = grid->GetCellLayoutMetrics(host, 0u, 1u);
    const D2D1_POINT_2F checkboxPoint =
        D2D1::Point2F((metrics.checkboxRect.left + metrics.checkboxRect.right) * 0.5f, (metrics.checkboxRect.top + metrics.checkboxRect.bottom) * 0.5f);
    const uint64_t invalidateCountBefore = host.DebugGetInvalidateCount();

    Require(grid->OnMouseDown(host, checkboxPoint, false, 0), "disabled grid checkbox click is handled");
    Require(delegate.toggleCount == 0u, "disabled grid checkbox click does not notify a toggle");
    Require(! model.IsChecked(0u), "disabled grid checkbox click leaves model state unchanged");
    Require(delegate.selectionChangedCount == 1u, "disabled grid checkbox click still selects the row");
    Require(grid->GetSelectionModel().GetCount() == 1u && grid->GetSelectionModel().IsSelected(1u), "disabled grid checkbox click keeps the hit row selected");
    Require(host.DebugGetInvalidateCount() > invalidateCountBefore, "disabled grid checkbox click invalidates the selected row for repaint");

    delegate.selectionChangedCount                  = 0u;
    const uint64_t doubleClickInvalidateCountBefore = host.DebugGetInvalidateCount();
    Require(grid->OnMouseDoubleClick(host, checkboxPoint, false, 0), "disabled grid checkbox double-click is handled");
    Require(delegate.toggleCount == 0u, "disabled grid checkbox double-click still does not notify a toggle");
    Require(delegate.rowActivatedCount == 0u, "disabled grid checkbox double-click does not activate the row");
    Require(delegate.selectionChangedCount == 0u, "disabled grid checkbox double-click keeps the existing selection stable");
    Require(host.DebugGetInvalidateCount() > doubleClickInvalidateCountBefore, "disabled grid checkbox double-click invalidates the selected row for repaint");
}

void TestGridCheckboxCellTextClickDoesNotToggle()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));

    CheckboxGridModel model(1u);
    model.SetRows({CheckboxGridModel::Row{.label = L"Alpha", .checked = false, .enabled = true}});

    RecordingCheckboxGridDelegate delegate(model);
    grid->SetModel(&model);
    grid->SetDelegate(&delegate);

    const GridCellLayoutMetrics metrics = grid->GetCellLayoutMetrics(host, 0u, 1u);
    const D2D1_POINT_2F textPoint =
        D2D1::Point2F((metrics.textRect.left + metrics.textRect.right) * 0.5f, (metrics.textRect.top + metrics.textRect.bottom) * 0.5f);

    Require(grid->OnMouseDown(host, textPoint, false, 0), "grid checkbox-row text click is handled");
    Require(delegate.toggleCount == 0u, "grid text click inside a checkbox cell does not toggle the checkbox");
    Require(! model.IsChecked(0u), "grid text click leaves checkbox state unchanged");
    Require(delegate.selectionChangedCount == 1u, "grid text click still selects the row");
}

void TestGridSpaceTogglesActiveCheckboxColumnAcrossRows()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));

    CheckboxGridModel model(1u);
    model.SetRows({
        CheckboxGridModel::Row{.label = L"Alpha", .checked = false, .enabled = true},
        CheckboxGridModel::Row{.label = L"Beta", .checked = false, .enabled = true},
    });

    RecordingCheckboxGridDelegate delegate(model);
    grid->SetModel(&model);
    grid->SetDelegate(&delegate);
    host.SetFocusControl(grid);

    const GridCellLayoutMetrics row0Metrics = grid->GetCellLayoutMetrics(host, 0u, 1u);
    const D2D1_POINT_2F row0CheckboxPoint   = D2D1::Point2F((row0Metrics.checkboxRect.left + row0Metrics.checkboxRect.right) * 0.5f,
                                                            (row0Metrics.checkboxRect.top + row0Metrics.checkboxRect.bottom) * 0.5f);

    Require(grid->OnMouseDown(host, row0CheckboxPoint, false, 0), "initial grid checkbox click is handled");
    Require(model.IsChecked(0u), "initial checkbox click checks the first row");

    delegate.toggleCount       = 0u;
    delegate.lastToggleRow     = 0u;
    delegate.lastToggleColumn  = 0u;
    delegate.lastToggleChecked = false;

    Require(grid->OnKeyDown(host, VK_DOWN, 0), "grid down key moves to the next row");
    Require(grid->GetSelectionModel().IsSelected(2u), "grid down key moves selection to the second row");
    Require(grid->OnKeyDown(host, VK_SPACE, 0), "grid space key toggles the active checkbox column");
    Require(delegate.toggleCount == 1u, "grid space key notifies one checkbox toggle");
    Require(delegate.lastToggleRow == 1u && delegate.lastToggleColumn == 1u, "grid space key preserves the active checkbox column across rows");
    Require(delegate.lastToggleChecked, "grid space key requests the checked state");
    Require(model.IsChecked(1u), "grid space key updates the second-row checkbox state");
}

void TestGridSpaceOnDisabledCheckboxColumnIsHandledWithoutToggling()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));

    CheckboxGridModel model(1u);
    model.SetRows({
        CheckboxGridModel::Row{.label = L"Alpha", .checked = false, .enabled = true},
        CheckboxGridModel::Row{.label = L"Beta", .checked = false, .enabled = false},
    });

    RecordingCheckboxGridDelegate delegate(model);
    grid->SetModel(&model);
    grid->SetDelegate(&delegate);
    host.SetFocusControl(grid);

    const GridCellLayoutMetrics row0Metrics = grid->GetCellLayoutMetrics(host, 0u, 1u);
    const D2D1_POINT_2F row0CheckboxPoint   = D2D1::Point2F((row0Metrics.checkboxRect.left + row0Metrics.checkboxRect.right) * 0.5f,
                                                            (row0Metrics.checkboxRect.top + row0Metrics.checkboxRect.bottom) * 0.5f);

    Require(grid->OnMouseDown(host, row0CheckboxPoint, false, 0), "initial enabled grid checkbox click is handled");
    Require(model.IsChecked(0u), "initial enabled checkbox click checks the first row");

    delegate.toggleCount       = 0u;
    delegate.lastToggleRow     = 0u;
    delegate.lastToggleColumn  = 0u;
    delegate.lastToggleChecked = false;

    Require(grid->OnKeyDown(host, VK_DOWN, 0), "grid down key moves to the disabled checkbox row");
    Require(grid->GetSelectionModel().IsSelected(2u), "grid down key selects the disabled checkbox row");
    Require(grid->OnKeyDown(host, VK_SPACE, 0), "grid space key is consumed on a disabled checkbox column");
    Require(delegate.toggleCount == 0u, "grid space key on a disabled checkbox does not notify a toggle");
    Require(! model.IsChecked(1u), "grid space key on a disabled checkbox leaves the model state unchanged");
    Require(grid->GetSelectionModel().IsSelected(2u), "grid space key on a disabled checkbox preserves the selected row");
}

void TestDedicatedCheckboxColumnCentersIndicatorAndToggles()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 280.0f, 120.0f));
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 280.0f, 120.0f));

    DedicatedCheckboxColumnGridModel model;
    DedicatedCheckboxGridDelegate delegate(model);
    grid->SetModel(&model);
    grid->SetDelegate(&delegate);

    const GridCellLayoutMetrics metrics = grid->GetCellLayoutMetrics(host, 0u, 0u);
    Require(metrics.hasCheckbox, "dedicated checkbox column reports checkbox presence");
    Require(! metrics.hasIcon, "dedicated checkbox column does not fabricate icon presence");
    Require(! metrics.hasBadge, "dedicated checkbox column does not fabricate badge presence");
    RequireRectHasArea(metrics.checkboxRect, "dedicated checkbox column checkbox rect has area");
    Require(metrics.textRect.right <= metrics.textRect.left + 0.5f, "dedicated checkbox column collapses the text rect");

    const float checkboxCenterX = (metrics.checkboxRect.left + metrics.checkboxRect.right) * 0.5f;
    const float cellCenterX     = (metrics.cellRect.left + metrics.cellRect.right) * 0.5f;
    RequireFloatNear(checkboxCenterX, cellCenterX, 1.0f, "dedicated checkbox indicator is centered within the column");

    const D2D1_POINT_2F checkboxPoint = D2D1::Point2F(checkboxCenterX, (metrics.checkboxRect.top + metrics.checkboxRect.bottom) * 0.5f);
    Require(grid->OnMouseDown(host, checkboxPoint, false, 0), "dedicated checkbox click is handled");
    Require(delegate.toggleCount == 1u, "dedicated checkbox click notifies one toggle");
    Require(delegate.lastToggleRow == 0u && delegate.lastToggleColumn == 0u, "dedicated checkbox click targets the dedicated column");
    Require(delegate.lastToggleChecked, "dedicated checkbox click requests the checked state");
    Require(model.IsChecked(), "dedicated checkbox click updates the model state");

    delegate.toggleCount       = 0u;
    delegate.lastToggleRow     = 0u;
    delegate.lastToggleColumn  = 0u;
    delegate.lastToggleChecked = true;
    host.SetFocusControl(grid);
    Require(grid->OnKeyDown(host, VK_SPACE, 0), "space toggles the dedicated checkbox column");
    Require(delegate.toggleCount == 1u, "space notifies one dedicated checkbox toggle");
    Require(delegate.lastToggleRow == 0u && delegate.lastToggleColumn == 0u, "space preserves the dedicated checkbox column");
    Require(! delegate.lastToggleChecked, "space requests the unchecked state from the dedicated checkbox column");
    Require(! model.IsChecked(), "space updates the dedicated checkbox model state");
}

void TestToggleMetricsMatchPreferencesWidthBudget()
{
    using namespace DxUi;

    Toggle toggle;
    toggle.SetStateLabels(L"Off", L"Pretty");
    toggle.SetBounds(D2D1::RectF(0.0f, 0.0f, 90.0f, 28.0f));

    const ToggleLayoutMetrics metrics = toggle.GetLayoutMetrics();
    RequireFloatNear(metrics.trackRect.right - metrics.trackRect.left, 34.0f, 0.0001f, "toggle track width matches shared preferences sizing budget");
    RequireFloatNear(metrics.trackRect.right, 85.0f, 0.0001f, "toggle track reserves the expected trailing padding inside a 90-dip row");
    RequireFloatNear(metrics.textRect.left, 7.0f, 0.0001f, "toggle text starts after the shared left padding");
    RequireFloatNear(metrics.textRect.right, 43.0f, 0.0001f, "toggle text rect preserves the expected room before the track");
}

void TestMnemonicTextIndexFindsFirstCaseInsensitiveMatch()
{
    using DxUi::FindMnemonicTextIndex;

    const auto match = FindMnemonicTextIndex(L"Find Files", L'f');
    Require(match.has_value() && match.value() == 0u, "mnemonic display helper finds first case-insensitive match");
}

void TestMnemonicTextIndexReturnsNoMatchWhenAbsent()
{
    using DxUi::FindMnemonicTextIndex;

    const auto match = FindMnemonicTextIndex(L"Search", L'z');
    Require(! match.has_value(), "mnemonic display helper returns no match when absent");
}

void TestMnemonicTextIndexUsesExplicitAmpersandMnemonic()
{
    using DxUi::FindMnemonicTextIndex;

    const auto match = FindMnemonicTextIndex(L"&Close", L'c');
    Require(match.has_value() && match.value() == 0u, "mnemonic display helper honors explicit ampersand mnemonics");
}

void TestMnemonicTextIndexTreatsEscapedAmpersandAsLiteralDisplayText()
{
    using DxUi::FindMnemonicTextIndex;

    const auto match = FindMnemonicTextIndex(L"Save && Exit", L'&');
    Require(match.has_value() && match.value() == 5u, "mnemonic display helper counts escaped ampersands in display coordinates");
}

void TestThroughputGraphHonorsMotionRainbowAndHighContrastContracts()
{
    using namespace DxUi;

    auto progress = std::make_shared<ProgressBar>();
    progress->SetSegmentedValues(80.0, 35.0, D2D1::ColorF(0.65f, 0.38f, 0.0f));
    Require(progress->HasSegmentedValues(), "progress bar retains the hosted two-segment verification model");
    progress->ClearSegmentedValues();
    Require(! progress->HasSegmentedValues(), "progress bar clears the verification segment for ordinary progress");

    const D2D1_COLOR_F normalizedStart = ThroughputGraphColorFromHue(0.0f, true);
    const D2D1_COLOR_F normalizedEnd   = ThroughputGraphColorFromHue(360.0f, true);
    Require(normalizedStart.r == normalizedEnd.r && normalizedStart.g == normalizedEnd.g && normalizedStart.b == normalizedEnd.b &&
                normalizedStart.a == normalizedEnd.a,
            "throughput graph exposes one normalized hue-to-color contract for graph and related stream UI");
    Require(! ShouldRenderThroughputGraphBands(false, true, false, 1u), "ordinary-theme throughput bands stay off for one admitted stream");
    Require(ShouldRenderThroughputGraphBands(false, true, false, 2u), "ordinary-theme throughput bands engage for concurrent admitted streams");
    Require(ShouldRenderThroughputGraphBands(true, true, false, 1u), "Rainbow throughput bands may color one admitted stream");
    Require(! ShouldRenderThroughputGraphBands(true, true, true, 2u), "High Contrast suppresses throughput hue bands");

    WindowHost host;
    ThemePalette palette{};
    palette.reducedMotion = false;
    palette.highContrast  = false;
    host.SetTheme(palette);

    auto root   = std::make_unique<Panel>();
    auto* graph = root->AddChild<ThroughputGraph>();
    graph->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 80.0f));
    graph->SetRainbowMode(true);
    graph->SetPerStreamBands(true);
    host.SetRoot(std::move(root));
    // W5.4 (review L3): a sample set before the graph's first paint lands at once; a windowless host paints nothing, so the
    // graph is marked painted and its changes move.
    MarkPaintedForTest(*graph);
    // A transition starts on the host's clock (W3.4), here pinned to the first tick below.
    host.DebugSetAnimationClockForTest(100u);
    const auto releaseClock = wil::scope_exit([&host]() noexcept { host.DebugSetAnimationClockForTest(std::nullopt); });

    std::array<ThroughputGraphSample, 2u> samples{};
    samples[0].value          = 10.0;
    samples[0].hueDegrees     = 20.0f;
    samples[0].hueWeights[0]  = ThroughputGraphHueWeight{20.0f, 1.0, 0u};
    samples[0].hueWeightCount = 1u;
    samples[1].value          = 20.0;
    samples[1].hueDegrees     = 220.0f;
    samples[1].hueWeights[0]  = ThroughputGraphHueWeight{20.0f, 1.0, 0u};
    samples[1].hueWeights[1]  = ThroughputGraphHueWeight{220.0f, 1.0, 1u};
    samples[1].hueWeightCount = 2u;
    graph->SetSamples(samples);
    constexpr std::array<double, 2u> verificationSamples{{0.0, 7.0}};
    graph->SetSecondarySamples(verificationSamples);
    graph->SetSecondarySeriesColor(D2D1::ColorF(0.65f, 0.38f, 0.0f));
    graph->SetCurrentValueMarker(16.0, L"16 B/s");

    ThroughputGraphDebugState state = graph->GetDebugState();
    Require(state.sampleCount == 2u && state.hueBandCount == 3u, "throughput graph retains samples and per-stream hue bands");
    Require(state.secondarySeriesVisible && state.secondarySeriesColorCustomized,
            "throughput graph exposes the distinct themed verification-throughput series");
    Require(state.transitionActive, "throughput graph eases a changed latest sample when motion is enabled");
    Require(state.currentValueMarkerVisible && state.targetCurrentValue == 16.0, "throughput graph retains the current effective-bandwidth marker");
    static_cast<void>(graph->Tick(host, 100u));
    static_cast<void>(graph->Tick(host, 180u));
    state = graph->GetDebugState();
    Require(state.displayedLatestValue > 0.0 && state.displayedLatestValue < state.targetLatestValue,
            "throughput graph exposes an intermediate eased latest value");
    Require(state.displayedCurrentValue > 0.0 && state.displayedCurrentValue < state.targetCurrentValue,
            "throughput graph exposes an intermediate eased current-bandwidth marker");
    // W5.4: the values move under spring.control, which settles later than the 160 ms curve it replaced.
    static_cast<void>(graph->Tick(host, 2'100u));
    state = graph->GetDebugState();
    Require(! state.transitionActive && state.displayedLatestValue == state.targetLatestValue,
            "throughput graph completes its bounded latest-value transition");
    Require(state.displayedCurrentValue == state.targetCurrentValue, "throughput graph completes its bounded current-bandwidth marker transition");

    graph->Paint(host);
    state = graph->GetDebugState();
    Require(state.usesRainbowStroke && ! state.highContrast, "normal-contrast throughput graph enables its rainbow stroke contract");

    palette.highContrast = true;
    host.SetTheme(palette);
    graph->Paint(host);
    state = graph->GetDebugState();
    Require(state.highContrast && ! state.usesRainbowStroke, "high contrast suppresses rainbow throughput strokes");

    palette.highContrast  = false;
    palette.reducedMotion = true;
    host.SetTheme(palette);
    samples[1].value = 40.0;
    graph->SetSamples(samples);
    graph->SetCurrentValueMarker(32.0, L"32 B/s");
    graph->Paint(host);
    state = graph->GetDebugState();
    Require(state.reducedMotion && ! state.transitionActive && state.displayedLatestValue == state.targetLatestValue,
            "reduced motion snaps throughput graph updates to the target value");
    Require(state.displayedCurrentValue == state.targetCurrentValue, "reduced motion snaps the current-bandwidth marker while keeping it visible");
}

void TestScrollPanelChildCallbacksCanClearChildrenSafely()
{
    using namespace DxUi;

    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* scroll = root->AddChild<ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 140.0f, 100.0f));
    scroll->SetContentHeight(100.0f);
    ScrollPanelReentrancyProbeState captureState;
    auto* captureChild = scroll->AddChild<ScrollPanelClearingChild>(*scroll, captureState);
    captureChild->SetBounds(D2D1::RectF(0.0f, 0.0f, 120.0f, 40.0f));
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 140.0f, 100.0f));

    Require(scroll->OnMouseDown(host, D2D1::Point2F(12.0f, 12.0f), false, 0), "scroll panel forwards mouse-down to clearing child");
    Require(captureState.mouseDownCount == 1u, "clearing child receives one mouse-down before clearing children");
    Require(! scroll->OnMouseUp(host, D2D1::Point2F(12.0f, 12.0f), false, 0), "scroll panel does not reuse a cleared captured child on mouse-up");
    Require(captureState.mouseMoveCount == 0u, "cleared captured child is not reused after mouse-down");

    auto* hoverChild = scroll->AddChild<ScrollPanelClearingChild>(*scroll, captureState);
    hoverChild->SetBounds(D2D1::RectF(0.0f, 0.0f, 120.0f, 40.0f));
    Require(scroll->OnMouseMove(host, D2D1::Point2F(12.0f, 12.0f), 0), "scroll panel forwards hover-enter to clearing child");
    Require(captureState.hoverEnterCount == 1u, "clearing child receives one hover-enter before clearing children");
    Require(captureState.mouseMoveCount == 0u, "cleared hovered child is not reused for mouse-move");
}

struct ScrollPanelDetachProbeState
{
    size_t mouseDownCount   = 0u;
    size_t mouseMoveCount   = 0u;
    size_t mouseUpCount     = 0u;
    size_t mouseLeaveCount  = 0u;
    size_t hoverLeaveCount  = 0u;
    size_t captureLostCount = 0u;
    // Runs last in OnCaptureLost, so it may destroy the probe.
    std::function<void()> onCaptureLost;
    std::function<void()> onHoverLeave;
};

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class ScrollPanelDetachProbe final : public DxUi::Control
{
public:
    explicit ScrollPanelDetachProbe(ScrollPanelDetachProbeState& state) noexcept : _state(&state)
    {
    }

    void Paint(DxUi::ControlHost& /*host*/) const override
    {
    }

    bool OnMouseDown(DxUi::ControlHost& /*host*/, D2D1_POINT_2F /*point*/, bool rightButton, UINT /*modifiers*/) override
    {
        ++_state->mouseDownCount;
        return ! rightButton;
    }

    bool OnMouseMove(DxUi::ControlHost& /*host*/, D2D1_POINT_2F /*point*/, UINT /*modifiers*/) override
    {
        ++_state->mouseMoveCount;
        return true;
    }

    bool OnMouseUp(DxUi::ControlHost& /*host*/, D2D1_POINT_2F /*point*/, bool /*rightButton*/, UINT /*modifiers*/) override
    {
        ++_state->mouseUpCount;
        return true;
    }

    bool OnMouseLeave(DxUi::ControlHost& /*host*/) override
    {
        ++_state->mouseLeaveCount;
        return true;
    }

protected:
    void OnHoverChanged(DxUi::ControlHost& host, bool hovered) override
    {
        if (! hovered)
        {
            ++_state->hoverLeaveCount;
        }
        Control::OnHoverChanged(host, hovered);
        if (! hovered)
        {
            if (ScrollPanelDetachProbeState* const state = _state; state->onHoverLeave)
                state->onHoverLeave();
        }
    }

    void OnCaptureLost(DxUi::ControlHost& host) override
    {
        ++_state->captureLostCount;
        Control::OnCaptureLost(host);
        if (ScrollPanelDetachProbeState* const state = _state; state->onCaptureLost)
            state->onCaptureLost();
    }

private:
    ScrollPanelDetachProbeState* _state = nullptr;
};
#pragma warning(pop)

void TestPanelLegacyDetachNotificationCall()
{
    using namespace DxUi;
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class DerivedPanel final : public Panel
    {
    public:
        void Notify(Control& child) noexcept
        {
            NotifyContainersOfDetaching(child);
        }
        unsigned calls = 0u;

    protected:
        void OnDescendantDetaching(Control& /*child*/) noexcept override
        {
            ++calls;
        }
    };
#pragma warning(pop)
    DerivedPanel panel;
    auto* child = panel.AddChild<Button>(L"Child");
    panel.Notify(*child);
    Require(panel.calls == 1u, "the existing one-argument protected notification retains its attached precommit phase");
}
void TestScrollPanelPreservesHoverWhenNestedExtractionIsRefused()
{
    using namespace DxUi;
    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* scroll = root->AddChild<ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0, 0, 300, 200));
    scroll->SetContentHeight(200);
    auto* list = scroll->AddChild<Panel>();
    list->SetBounds(D2D1::RectF(0, 0, 300, 100));
    ScrollPanelDetachProbeState state;
    auto* row = list->AddChild<ScrollPanelDetachProbe>(state);
    row->SetBounds(D2D1::RectF(0, 0, 200, 40));
    row->SetFocusable(true);
    host.SetRoot(std::move(root));
    host.GetRoot()->SetBounds(D2D1::RectF(0, 0, 320, 240));
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(50, 20), handled));
    Require(row->IsHovered(), "the nested row is hovered before extraction");
    host.SetFocusControl(row, false);
    bool restored = false;
    host.SetOnFocusChanged([&](Control* focused)
    {
        if (! restored && focused != row)
        {
            restored = true;
            host.SetFocusControl(row, false);
        }
    });
    auto refused = list->TakeChild(0u);
    Require(restored && ! refused && host.GetFocusControl() == row && row->IsHovered(),
            "refused extraction preserves callback-restored focus and the existing hover");
    Require(state.hoverLeaveCount == 0u && state.mouseLeaveCount == 0u, "refused extraction sends no spurious hover departure");
    host.SetOnFocusChanged({});
    auto taken = list->TakeChild(0u);
    Require(taken.get() == row && ! row->IsHovered() && state.hoverLeaveCount == 1u && state.mouseLeaveCount == 1u,
            "successful extraction ends the hover exactly once");
}
void TestScrollPanelCommittedHoverCallbackCanRetireHostRoot()
{
    using namespace DxUi;
    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* scroll = root->AddChild<ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0, 0, 300, 200));
    scroll->SetContentHeight(200);
    auto* list = scroll->AddChild<Panel>();
    list->SetBounds(D2D1::RectF(0, 0, 300, 100));
    ScrollPanelDetachProbeState state;
    auto* row = list->AddChild<ScrollPanelDetachProbe>(state);
    row->SetBounds(D2D1::RectF(0, 0, 200, 40));
    host.SetRoot(std::move(root));
    host.GetRoot()->SetBounds(D2D1::RectF(0, 0, 320, 240));
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(50, 20), handled));
    Require(row->IsHovered(), "the row is hovered before its committed removal");
    state.onHoverLeave = [&] { host.SetRoot({}); };
    auto taken         = list->TakeChild(0u);
    Require(taken.get() == row && host.GetRoot() == nullptr && state.hoverLeaveCount == 1u,
            "committed hover callback may retire the host root while the detached child survives");
}
void TestScrollPanelHoverDepartureStopsAfterHostRebinding()
{
    using namespace DxUi;
    WindowHost host;
    WindowHost destination;
    auto root       = std::make_unique<Panel>();
    auto* rootPanel = root.get();
    auto* scroll    = root->AddChild<ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0, 0, 300, 200));
    scroll->SetContentHeight(200);
    auto* list = scroll->AddChild<Panel>();
    list->SetBounds(D2D1::RectF(0, 0, 300, 100));
    ScrollPanelDetachProbeState state;
    auto* row = list->AddChild<ScrollPanelDetachProbe>(state);
    row->SetBounds(D2D1::RectF(0, 0, 200, 40));
    host.SetRoot(std::move(root));
    rootPanel->SetBounds(D2D1::RectF(0, 0, 320, 240));
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(50, 20), handled));
    Require(row->IsHovered(), "the row is hovered before its removal");
    state.onHoverLeave = [&] { destination.SetRoot(rootPanel->TakeChild(0u)); };
    auto taken         = list->TakeChild(0u);
    Require(taken.get() == row && destination.GetRoot() == scroll && state.hoverLeaveCount == 1u,
            "the hover callback can move its enclosing panel to another host");
    Require(state.mouseLeaveCount == 0u, "the old host sends no remaining leave callback after the panel changes hosts");
}
void TestScrollPanelEndsHoverOfARowTakenFromIt()
{
    using namespace DxUi;

    WindowHost host;
    auto root        = std::make_unique<Panel>();
    Panel* rootPanel = root.get();
    auto* scroll     = root->AddChild<ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
    scroll->SetContentHeight(400.0f);
    ScrollPanelDetachProbeState state;
    auto* row = scroll->AddChild<ScrollPanelDetachProbe>(state);
    row->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 40.0f));
    host.SetRoot(std::move(root));
    rootPanel->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(50, 20), handled));
    Require(row->IsHovered(), "the pointer hovers the ScrollPanel row");

    std::unique_ptr<Control> taken = scroll->TakeChild(0u);
    Require(taken.get() == row, "TakeChild returns the hovered row");
    Require(! row->IsHovered() && state.hoverLeaveCount == 1u && state.mouseLeaveCount == 1u,
            "the ScrollPanel ends the hover of a row taken from it while the row is still attached");
    taken.reset();

    // The panel no longer refers to the destroyed row (ASan reported a use-after-free here before the fix).
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(60, 25), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(60, 25), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(60, 25), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSELEAVE, 0, 0, handled));

    ScrollPanelDetachProbeState replacementState;
    auto* replacement = scroll->AddChild<ScrollPanelDetachProbe>(replacementState);
    replacement->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 40.0f));
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(50, 20), handled));
    Require(replacement->IsHovered() && replacementState.mouseMoveCount == 1u, "a row added afterwards is hovered normally");
}

void TestScrollPanelEndsTheGestureOfAPressedRowTakenFromIt()
{
    using namespace DxUi;

    WindowHost host;
    auto root        = std::make_unique<Panel>();
    Panel* rootPanel = root.get();
    auto* scroll     = root->AddChild<ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
    scroll->SetContentHeight(400.0f);
    ScrollPanelDetachProbeState state;
    auto* row = scroll->AddChild<ScrollPanelDetachProbe>(state);
    row->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 40.0f));
    host.SetRoot(std::move(root));
    rootPanel->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(50, 20), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(50, 20), handled));
    Require(state.mouseDownCount == 1u && host.GetCapturedControl() == scroll, "the ScrollPanel captures the pointer for its pressed row");

    std::unique_ptr<Control> taken = scroll->TakeChild(0u);
    Require(taken.get() == row, "TakeChild returns the pressed row");
    Require(state.captureLostCount == 1u, "the pressed row hears that its gesture ended before it leaves the panel");
    Require(host.GetCapturedControl() == nullptr, "the ScrollPanel releases the capture it held only for the taken row");
    Require(! row->IsHovered() && state.hoverLeaveCount == 1u, "the taken row is no longer hovered");

    // The row is detached but alive, as when it moves to another container: its old panel sends it nothing more.
    const size_t movesBefore = state.mouseMoveCount;
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(55, 22), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(55, 22), handled));
    Require(state.mouseMoveCount == movesBefore && state.mouseUpCount == 0u, "a taken row receives no pointer input through its old panel");
    Require(state.captureLostCount == 1u, "the ended gesture is not cancelled twice");

    taken.reset();
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(60, 25), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(60, 25), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(60, 25), handled));
}

void TestScrollPanelEndsTheGestureOfANestedRowItsPanelTakes()
{
    using namespace DxUi;

    WindowHost host;
    auto root        = std::make_unique<Panel>();
    Panel* rootPanel = root.get();
    auto* scroll     = root->AddChild<ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
    scroll->SetContentHeight(400.0f);
    auto* list = scroll->AddChild<Panel>();
    list->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 50.0f));
    ScrollPanelDetachProbeState state;
    auto* row = list->AddChild<ScrollPanelDetachProbe>(state);
    row->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 40.0f));
    host.SetRoot(std::move(root));
    rootPanel->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(50, 20), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(50, 20), handled));
    Require(state.mouseDownCount == 1u && host.GetCapturedControl() == scroll, "the ScrollPanel captures the pointer for a nested pressed row");

    // The row leaves through its own panel, not through the ScrollPanel: every enclosing container is told.
    std::unique_ptr<Control> taken = list->TakeChild(0u);
    Require(taken.get() == row, "the inner panel returns the pressed row");
    Require(state.captureLostCount == 1u && host.GetCapturedControl() == nullptr,
            "the enclosing ScrollPanel ends the gesture of a nested row and releases its capture");
    Require(! row->IsHovered() && state.hoverLeaveCount == 1u, "the enclosing ScrollPanel ends the hover of the nested row");
    taken.reset();

    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(55, 22), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(55, 22), handled));
}

void TestScrollPanelGestureOfAClearedNestedRowReachesNoSibling()
{
    using namespace DxUi;

    WindowHost host;
    auto root        = std::make_unique<Panel>();
    Panel* rootPanel = root.get();
    auto* scroll     = root->AddChild<ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
    scroll->SetContentHeight(400.0f);
    auto* list = scroll->AddChild<Panel>();
    list->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 50.0f));
    ScrollPanelDetachProbeState state;
    auto* row = list->AddChild<ScrollPanelDetachProbe>(state);
    row->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 40.0f));
    ScrollPanelDetachProbeState siblingState;
    auto* sibling = scroll->AddChild<ScrollPanelDetachProbe>(siblingState);
    sibling->SetBounds(D2D1::RectF(0.0f, 60.0f, 200.0f, 100.0f));
    host.SetRoot(std::move(root));
    rootPanel->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(50, 20), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(50, 20), handled));
    Require(state.mouseDownCount == 1u && host.GetCapturedControl() == scroll, "the ScrollPanel captures the pointer for a nested pressed row");

    // Clearing the inner panel destroys the pressed row without telling the ScrollPanel. The gesture still belongs to
    // the destroyed row: its moves and its release over a sibling reach nothing (and never the freed row).
    list->ClearChildren();
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(50, 70), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(50, 70), handled));
    Require(siblingState.mouseMoveCount == 0u && siblingState.mouseUpCount == 0u && siblingState.mouseDownCount == 0u,
            "the rest of a gesture whose row was destroyed reaches no sibling");
    Require(host.GetCapturedControl() == nullptr, "the release ends the gesture");

    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(50, 72), handled));
    Require(sibling->IsHovered() && siblingState.mouseMoveCount == 1u, "after the release the sibling is hovered normally");
}

// A row that leaves from inside a PageHost page or a TabControl tab still reaches the enclosing ScrollPanel's hook,
// although neither container is the panel's direct child.
void TestScrollPanelEndsTheGestureOfARowLeavingAPageOrATab()
{
    using namespace DxUi;
    {
        WindowHost host;
        auto root        = std::make_unique<Panel>();
        Panel* rootPanel = root.get();
        auto* scroll     = root->AddChild<ScrollPanel>();
        scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
        scroll->SetContentHeight(400.0f);
        auto* pageHost = scroll->AddChild<PageHost>();
        pageHost->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 100.0f));
        auto page        = std::make_unique<Panel>();
        Panel* pagePanel = page.get();
        ScrollPanelDetachProbeState state;
        auto* row = page->AddChild<ScrollPanelDetachProbe>(state);
        row->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 40.0f));
        pageHost->SetPage(std::move(page));
        host.SetRoot(std::move(root));
        rootPanel->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));

        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(50, 20), handled));
        static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(50, 20), handled));
        Require(state.mouseDownCount == 1u && host.GetCapturedControl() == scroll, "the ScrollPanel captures the pointer for a row on a page");

        std::unique_ptr<Control> taken = pagePanel->TakeChild(0u);
        Require(taken.get() == row, "the page returns the pressed row");
        Require(state.captureLostCount == 1u && host.GetCapturedControl() == nullptr && ! row->IsHovered() && state.hoverLeaveCount == 1u,
                "the ScrollPanel above the PageHost ends the gesture and the hover of the row");
        taken.reset();
        static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(55, 22), handled));
        static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(55, 22), handled));
    }
    {
        WindowHost host;
        auto root        = std::make_unique<Panel>();
        Panel* rootPanel = root.get();
        auto* scroll     = root->AddChild<ScrollPanel>();
        scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
        scroll->SetContentHeight(400.0f);
        auto* tabs = scroll->AddChild<TabControl>();
        tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 160.0f));
        auto* tabPage = tabs->AddTab<Panel>(L"First");
        Require(tabPage != nullptr, "the tab is added");
        host.SetRoot(std::move(root));
        rootPanel->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));
        const D2D1_RECT_F pageRect = tabPage->GetBounds();
        ScrollPanelDetachProbeState state;
        auto* row = tabPage->AddChild<ScrollPanelDetachProbe>(state);
        row->SetBounds(D2D1::RectF(pageRect.left, pageRect.top, pageRect.left + 200.0f, pageRect.top + 30.0f));

        bool handled            = false;
        const LPARAM overTheRow = MAKELPARAM(static_cast<int>(pageRect.left) + 50, static_cast<int>(pageRect.top) + 15);
        static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, overTheRow, handled));
        Require(row->IsHovered(), "the pointer hovers the row on the tab");

        std::unique_ptr<Control> takenTab = tabs->TakeTab(0u);
        Require(takenTab.get() == tabPage, "the TabControl returns the tab page");
        Require(! row->IsHovered() && state.hoverLeaveCount == 1u && state.mouseLeaveCount == 1u,
                "the ScrollPanel above the TabControl ends the hover of a row on the removed tab");
        takenTab.reset();
        static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, overTheRow, handled));
    }
}

// A capture-lost callback may retire the very row being detached (an application rebuilding its list); the ScrollPanel
// then asks nothing more of it, and a control the pointer reached meanwhile stays hovered.
void TestScrollPanelSurvivesACaptureCallbackThatRetiresTheDetachingRow()
{
    using namespace DxUi;

    WindowHost host;
    auto root        = std::make_unique<Panel>();
    Panel* rootPanel = root.get();
    auto* scroll     = root->AddChild<ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
    scroll->SetContentHeight(400.0f);
    auto* list = scroll->AddChild<Panel>();
    list->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 50.0f));
    ScrollPanelDetachProbeState state;
    list->AddChild<ScrollPanelDetachProbe>(state)->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 40.0f));
    ScrollPanelDetachProbeState siblingState;
    auto* sibling = scroll->AddChild<ScrollPanelDetachProbe>(siblingState);
    sibling->SetBounds(D2D1::RectF(0.0f, 60.0f, 200.0f, 100.0f));
    host.SetRoot(std::move(root));
    rootPanel->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(50, 20), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(50, 20), handled));
    Require(state.mouseDownCount == 1u && host.GetCapturedControl() == scroll, "the ScrollPanel captures the pointer for the pressed row");

    state.onCaptureLost = [&]
    {
        list->ClearChildren();
        static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(50, 80), handled));
    };
    Require(! list->TakeChild(0u), "a row its capture callback destroyed is not returned");
    Require(state.captureLostCount == 1u, "the pressed row heard that its gesture ended");
    Require(sibling->IsHovered() && siblingState.hoverLeaveCount == 0u, "the sibling the pointer reached meanwhile stays hovered");
    Require(host.GetCapturedControl() == nullptr, "the ScrollPanel releases the capture it held for the destroyed row");
}

// CR-26 of the 10 October review: a StackPanel child's extent lives as long as the child, so a control created at a
// destroyed child's address (common for an allocation of the same size right after a free) does not inherit it.
void TestStackPanelExtentsDoNotOutliveTheirChildren()
{
    using namespace DxUi;
    StackPanel panel;
    panel.SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 400.0f));
    for (size_t cycle = 0u; cycle < 64u; ++cycle)
    {
        auto* child = panel.AddChild<Button>(std::wstring(L"Temporary"));
        panel.SetChildExtent(child, 100.0f);
        Require(panel.GetContentExtent() == 100.0f, "a child's extent counts while the child lives");
        panel.ClearChildren();
        static_cast<void>(panel.AddChild<Button>(std::wstring(L"Fresh")));
        Require(panel.GetContentExtent() == 0.0f, "a new child has no extent of its own, wherever it was allocated");
        panel.ClearChildren();
    }
}

// CR-14 of the 10 October review: a TabControl that cannot take focus still removes or takes a page that holds focus,
// clearing that focus as Panel::TakeChild does, instead of silently keeping the page.
void TestNonFocusableTabControlRemovesAFocusedPage()
{
    using namespace DxUi;
    for (const bool take : {false, true})
    {
        WindowHost host;
        auto root        = std::make_unique<Panel>();
        Panel* rootPanel = root.get();
        auto* tabs       = root->AddChild<TabControl>();
        tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
        tabs->SetFocusable(false);
        Require(tabs->AddTab<Panel>(L"First") != nullptr, "the first tab is added");
        auto* second = tabs->AddTab<Panel>(L"Second");
        Require(second != nullptr, "the second tab is added");
        host.SetRoot(std::move(root));
        rootPanel->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));
        tabs->SetSelectedIndex(1u);
        const D2D1_RECT_F pageRect = second->GetBounds();
        auto* field                = second->AddChild<TextField>(L"draft");
        field->SetBounds(D2D1::RectF(pageRect.left, pageRect.top, pageRect.left + 200.0f, pageRect.top + 30.0f));
        host.SetFocusControl(field);
        Require(host.GetFocusControl() == field, "the field on the second page has focus");
        if (take)
        {
            std::unique_ptr<Control> taken = tabs->TakeTab(1u);
            Require(taken.get() == second, "the non-focusable TabControl gives up the focused page");
        }
        else
        {
            tabs->RemoveTab(1u);
        }
        Require(tabs->GetTabCount() == 1u && host.GetFocusControl() == nullptr, "the page leaves and takes the focus with it");
    }
}

// A capture released without a capture-loss callback (a child's Escape calls ReleaseMouseCapture) ends the gesture the
// ScrollPanel forwards: the next move is ordinary hover again instead of going to the pressed row.
void TestScrollPanelGestureEndsWhenTheCaptureIsReleasedSilently()
{
    using namespace DxUi;

    WindowHost host;
    auto root        = std::make_unique<Panel>();
    Panel* rootPanel = root.get();
    auto* scroll     = root->AddChild<ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
    scroll->SetContentHeight(400.0f);
    ScrollPanelDetachProbeState state;
    auto* row = scroll->AddChild<ScrollPanelDetachProbe>(state);
    row->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 40.0f));
    ScrollPanelDetachProbeState siblingState;
    auto* sibling = scroll->AddChild<ScrollPanelDetachProbe>(siblingState);
    sibling->SetBounds(D2D1::RectF(0.0f, 60.0f, 200.0f, 100.0f));
    host.SetRoot(std::move(root));
    rootPanel->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(50, 20), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(50, 20), handled));
    Require(host.GetCapturedControl() == scroll, "the ScrollPanel captures the pointer for the pressed row");

    host.ReleaseMouseCapture();
    const size_t rowMoves = state.mouseMoveCount;
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(50, 80), handled));
    Require(state.captureLostCount == 1u, "the pressed row hears that its gesture ended");
    Require(sibling->IsHovered() && siblingState.mouseMoveCount == 1u && state.mouseMoveCount == rowMoves,
            "the next move hovers the control under the pointer instead of reaching the pressed row");
}

void TestPanelCallbacksCanRemoveSiblingsAndDestroyTheirOwner()
{
    using namespace DxUi;

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class CallbackPanel final : public Panel
    {
    public:
        explicit CallbackPanel(std::function<void()> onHidden) : _onHidden(std::move(onHidden))
        {
        }

        size_t* hiddenCount = nullptr;
        void SetOnHidden(std::function<void()> callback)
        {
            _onHidden = std::move(callback);
        }
        void SetOnBoundsChanged(std::function<void()> callback)
        {
            _onBoundsChanged = std::move(callback);
        }

    protected:
        void OnBoundsChanged() noexcept override
        {
            std::function<void()> callback = std::move(_onBoundsChanged);
            if (callback)
            {
                callback();
            }
        }

        void OnHidden() noexcept override
        {
            if (hiddenCount)
            {
                ++*hiddenCount;
            }
            std::function<void()> callback = std::move(_onHidden);
            if (callback)
            {
                callback();
            }
        }

    private:
        std::function<void()> _onHidden;
        std::function<void()> _onBoundsChanged;
    };
#pragma warning(pop)

    // Removing the next sibling from the first child's callback must not invalidate the iteration or skip the
    // surviving sibling that shifts into its place.
    {
        auto panel                   = std::make_unique<Panel>();
        size_t laterChildHiddenCount = 0u;
        panel->AddChild<CallbackPanel>([&] { panel->GetChildren()[1].reset(); });
        panel->AddChild<CallbackPanel>(std::function<void()>{});
        auto* later        = panel->AddChild<CallbackPanel>(std::function<void()>{});
        later->hiddenCount = &laterChildHiddenCount;
        panel->SetVisible(false);
        Require(laterChildHiddenCount == 1u, "Panel propagation reaches the sibling shifted into a removed slot");
    }

    // SetVisible and SetBounds must stop after a child callback destroys that child.
    {
        auto panel  = std::make_unique<Panel>();
        auto* child = panel->AddChild<CallbackPanel>([&] { panel->ClearChildren(); });
        child->SetVisible(true);
        child->SetVisible(false);
        Require(panel->GetLogicalChildCount() == 0u, "OnHidden may destroy its child without a stale post-callback access");
    }
    {
        auto panel  = std::make_unique<Panel>();
        auto* child = panel->AddChild<CallbackPanel>(std::function<void()>{});
        child->SetBounds(D2D1::RectF(0.0f, 0.0f, 10.0f, 10.0f));
        child->SetOnBoundsChanged([&] { panel->ClearChildren(); });
        child->SetBounds(D2D1::RectF(1.0f, 0.0f, 11.0f, 10.0f));
        Require(panel->GetLogicalChildCount() == 0u, "OnBoundsChanged may destroy its child without a stale invalidate");
    }

    // The child propagation loop must stop using the owner after a callback replaces the host root.
    {
        WindowHost host;
        auto root             = std::make_unique<Panel>();
        auto* panel           = root->AddChild<Panel>();
        auto replacement      = std::make_unique<Panel>();
        Panel* replacementPtr = replacement.get();
        panel->AddChild<CallbackPanel>([&] { host.SetRoot(std::move(replacement)); });
        host.SetRoot(std::move(root));
        panel->SetVisible(false);
        Require(host.GetRoot() == replacementPtr, "child callback can replace the host root during Panel propagation");
    }
}

enum class PanelTraversalKind : uint8_t
{
    Paint,
    PaintOverlay,
    Tick,
    HitTest,
    HitTestOverlay,
};

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626)
struct PanelTraversalCallbackState final
{
    DxUi::WindowHost* host = nullptr;
    DxUi::Panel* owner     = nullptr;
    bool replaceRoot       = false;
    std::unique_ptr<DxUi::Panel> replacementRoot;
    DxUi::Panel* replacementRootAddress = nullptr;
    DxUi::Control* triggerChildAddress  = nullptr;
    std::function<void()> retire;
    size_t triggerCalls = 0u;
    size_t siblingCalls = 0u;
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class PanelTraversalTestPanel final : public DxUi::Panel
{
public:
    [[nodiscard]] DxUi::Control* TestHit(D2D1_POINT_2F point)
    {
        return HitTest(point);
    }

    [[nodiscard]] DxUi::Control* TestOverlayHit(D2D1_POINT_2F point)
    {
        return HitTestOverlay(point);
    }
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class PanelTraversalCallbackChild final : public DxUi::Control
{
public:
    using DxUi::Control::HitTest;
    using DxUi::Control::HitTestOverlay;
    PanelTraversalCallbackChild(PanelTraversalCallbackState& state, bool triggersRetirement) noexcept : _state(&state), _triggersRetirement(triggersRetirement)
    {
    }

    void Paint(DxUi::ControlHost& /*host*/) const override
    {
        Visit();
    }

    void PaintOverlay(DxUi::ControlHost& /*host*/) const override
    {
        Visit();
    }

    bool Tick(DxUi::ControlHost& /*host*/, uint64_t /*nowTickMs*/) override
    {
        Visit();
        return false;
    }

protected:
    [[nodiscard]] DxUi::Control* HitTest(D2D1_POINT_2F /*point*/) override
    {
        Visit();
        return this;
    }

    [[nodiscard]] DxUi::Control* HitTestOverlay(D2D1_POINT_2F /*point*/) override
    {
        Visit();
        return this;
    }

private:
    void Visit() const
    {
        PanelTraversalCallbackState* const state = _state;
        if (! _triggersRetirement)
        {
            ++state->siblingCalls;
            return;
        }

        ++state->triggerCalls;
        // The callable and its capture storage belong to the test fixture, not this control. The callback may destroy
        // this child, its owner, and the entire old root before returning.
        state->retire();
    }

    PanelTraversalCallbackState* _state = nullptr;
    bool _triggersRetirement            = false;
};
#pragma warning(pop)

void TestPanelTraversalCallbacksCanRetireOwnerSafely()
{
    using namespace DxUi;
    constexpr D2D1_POINT_2F point{5.0f, 5.0f};

    for (const PanelTraversalKind traversal : {PanelTraversalKind::Paint,
                                               PanelTraversalKind::PaintOverlay,
                                               PanelTraversalKind::Tick,
                                               PanelTraversalKind::HitTest,
                                               PanelTraversalKind::HitTestOverlay})
    {
        for (const bool replaceRoot : {false, true})
        {
            WindowHost host;
            PanelTraversalCallbackState state;
            state.host        = &host;
            state.replaceRoot = replaceRoot;
            auto root         = std::make_unique<PanelTraversalTestPanel>();
            auto* const owner = root.get();
            state.owner       = owner;
            owner->SetBounds(D2D1::RectF(0.0f, 0.0f, 40.0f, 40.0f));

            const bool reverseTraversal = traversal == PanelTraversalKind::HitTest || traversal == PanelTraversalKind::HitTestOverlay;
            if (reverseTraversal)
            {
                owner->AddChild<PanelTraversalCallbackChild>(state, false);
                state.triggerChildAddress = owner->AddChild<PanelTraversalCallbackChild>(state, true);
            }
            else
            {
                state.triggerChildAddress = owner->AddChild<PanelTraversalCallbackChild>(state, true);
                owner->AddChild<PanelTraversalCallbackChild>(state, false);
            }

            state.retire = [&state]()
            {
                if (state.replaceRoot)
                {
                    state.replacementRoot        = std::make_unique<Panel>();
                    state.replacementRootAddress = state.replacementRoot.get();
                    state.host->SetRoot(std::move(state.replacementRoot));
                    return;
                }

                state.owner->ClearChildren();
            };
            host.SetRoot(std::move(root));
            // SetRoot assigns the root's host-sized bounds (the default test host is 0x0), so restore the
            // explicit hit-test extent after installation.
            owner->SetBounds(D2D1::RectF(0.0f, 0.0f, 40.0f, 40.0f));

            Control* hit = nullptr;
            switch (traversal)
            {
                case PanelTraversalKind::Paint: owner->Paint(host); break;
                case PanelTraversalKind::PaintOverlay: owner->PaintOverlay(host); break;
                case PanelTraversalKind::Tick: static_cast<void>(owner->Tick(host, 1u)); break;
                case PanelTraversalKind::HitTest: hit = owner->TestHit(point); break;
                case PanelTraversalKind::HitTestOverlay: hit = owner->TestOverlayHit(point); break;
            }

            Require(state.triggerCalls == 1u, "Panel traversal invokes the retiring child exactly once");
            Require(state.siblingCalls == 0u, "Panel traversal does not call an old sibling after retirement");
            if (replaceRoot)
            {
                Require(host.GetRoot() == state.replacementRootAddress, "the replacement root remains current after Panel traversal returns");
                if (traversal == PanelTraversalKind::HitTest || traversal == PanelTraversalKind::HitTestOverlay)
                {
                    Require(hit == nullptr, "Panel hit testing never returns a retired control after root replacement");
                }
            }
            else
            {
                Require(host.GetRoot() == owner && owner->GetLogicalChildCount() == 0u,
                        "clearing children retires the hit child while leaving its parent alive");
                if (traversal == PanelTraversalKind::HitTest || traversal == PanelTraversalKind::HitTestOverlay)
                {
                    Require(hit != state.triggerChildAddress, "Panel hit testing does not return a retired child after ClearChildren");
                }
            }
        }
    }
}

void TestPageHostOutgoingPaintCanReplaceItsPageWithoutLeakingDrawingState()
{
    using namespace DxUi;

    struct State final
    {
        PageHost* pageHost               = nullptr;
        bool replaceOnPaint              = true;
        bool replaceFromOverlay          = false;
        size_t outgoingPaintCalls        = 0u;
        size_t outgoingOverlayPaintCalls = 0u;
        size_t incomingPaintCalls        = 0u;
        size_t incomingOverlayPaintCalls = 0u;
        Control* replacementPage         = nullptr;
    };

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class OutgoingPage final : public Panel
    {
    public:
        explicit OutgoingPage(State& state) noexcept : _state(&state)
        {
        }

        void Paint(ControlHost& /*host*/) const override
        {
            State* const state = _state;
            ++state->outgoingPaintCalls;
            if (! state->replaceFromOverlay)
            {
                ReplacePage(state);
            }
        }

        void PaintOverlay(ControlHost& /*host*/) const override
        {
            State* const state = _state;
            ++state->outgoingOverlayPaintCalls;
            if (state->replaceFromOverlay)
            {
                ReplacePage(state);
            }
        }

    private:
        static void ReplacePage(State* state)
        {
            if (! state->replaceOnPaint)
            {
                return;
            }
            state->replaceOnPaint  = false;
            auto replacement       = std::make_unique<Panel>();
            state->replacementPage = replacement.get();
            state->pageHost->SetPage(std::move(replacement));
        }

        State* _state = nullptr;
    };
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class IncomingPage final : public Panel
    {
    public:
        explicit IncomingPage(State& state) noexcept : _state(&state)
        {
        }

        void Paint(ControlHost& /*host*/) const override
        {
            ++_state->incomingPaintCalls;
        }

        void PaintOverlay(ControlHost& /*host*/) const override
        {
            ++_state->incomingOverlayPaintCalls;
        }

    private:
        State* _state = nullptr;
    };
#pragma warning(pop)

    for (const bool replaceFromOverlay : {false, true})
    {
        State state;
        state.replaceFromOverlay = replaceFromOverlay;
        AttachedHostWindow window;
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        window.PumpMessages();
        WindowHost& host         = window.Host();
        auto root                = std::make_unique<Panel>();
        PageHost* const pageHost = root->AddChild<PageHost>();
        state.pageHost           = pageHost;
        host.SetRoot(std::move(root));
        pageHost->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
        pageHost->SetPage(std::make_unique<OutgoingPage>(state));
        pageHost->SetPage(std::make_unique<IncomingPage>(state));
        pageHost->DebugFreezeTransitionProgress(0.0f);
        Require(pageHost->HasActiveTransition(), "the outgoing page participates in an active transition");

        WindowHostBitmapCapture firstCapture;
        Require(! host.DebugCaptureBitmap(firstCapture), "page replacement during transition paint discards the incomplete frame");
        Require(state.outgoingPaintCalls == 1u, "the outgoing page paint callback runs once during the transition frame");
        Require(pageHost->GetPage() == state.replacementPage, "the page installed by the outgoing callback remains current");
        if (replaceFromOverlay)
        {
            Require(state.outgoingOverlayPaintCalls == 1u, "the outgoing page overlay callback runs once");
            Require(state.incomingOverlayPaintCalls == 0u, "replacing the outgoing page stops the stale incoming overlay paint");
        }
        else
        {
            Require(state.incomingPaintCalls == 0u, "replacing the outgoing page stops the stale incoming-page paint");
        }

        WindowHostBitmapCapture recoveredCapture;
        Require(host.DebugCaptureBitmap(recoveredCapture), "a later capture succeeds after the outgoing callback replaces its page");
        const auto pageBounds = pageHost->GetPage()->GetBounds();
        const auto hostBounds = pageHost->GetBounds();
        Require(pageBounds.left == hostBounds.left && pageBounds.top == hostBounds.top && pageBounds.right == hostBounds.right &&
                    pageBounds.bottom == hostBounds.bottom,
                "the next preparation lays out the replacement page without a resize or animation tick");
    }
}

void TestPageHostHitTestingRejectsAChildFromAReplacedPage()
{
    using namespace DxUi;

    struct State final
    {
        PageHost* pageHost  = nullptr;
        Control* oldPage    = nullptr;
        size_t hitTestCalls = 0u;
    } state;

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class ReplacingHitPage final : public Panel
    {
    public:
        using Panel::HitTest;
        explicit ReplacingHitPage(State& state) : _state(&state)
        {
            _staleChild = AddChild<Button>(L"retired");
        }

    protected:
        Control* HitTest(D2D1_POINT_2F /*point*/) override
        {
            State* const state        = _state;
            Control* const staleChild = _staleChild;
            ++state->hitTestCalls;
            state->pageHost->SetPage(std::make_unique<Panel>());
            return staleChild;
        }

    private:
        State* _state        = nullptr;
        Control* _staleChild = nullptr;
    };
#pragma warning(pop)

    WindowHost host;
    auto theme          = host.GetTheme();
    theme.reducedMotion = true;
    host.SetTheme(theme);
    auto root      = std::make_unique<Panel>();
    auto* pageHost = root->AddChild<PageHost>();
    state.pageHost = pageHost;
    host.SetRoot(std::move(root));
    host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 80.0f, 60.0f));
    pageHost->SetBounds(D2D1::RectF(0.0f, 0.0f, 80.0f, 60.0f));
    auto firstPage = std::make_unique<ReplacingHitPage>(state);
    state.oldPage  = firstPage.get();
    pageHost->SetPage(std::move(firstPage));

    const Control* const hit = host.DebugHitTestControl(D2D1::Point2F(5.0f, 5.0f));
    Require(state.hitTestCalls == 1u, "the current page's hit callback runs exactly once");
    Require(pageHost->GetPage() != state.oldPage && hit == nullptr,
            "the host rejects the old hit geometry when a callback replaces the page and retires the reported child");
    Require(host.DebugHitTestControl(D2D1::Point2F(5.0f, 5.0f)) == pageHost->GetPage(),
            "a fresh hit resolves the live replacement page after the stale query is rejected");
}

void TestScrollPanelQueriesAndPaintStopAfterRootRetirement()
{
    using namespace DxUi;

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626)
    struct QueryState final
    {
        WindowHost* host = nullptr;
        std::unique_ptr<Panel> replacementRoot;
        Panel* replacementAddress  = nullptr;
        size_t hitTestCalls        = 0u;
        size_t overlayHitTestCalls = 0u;
        size_t paintCalls          = 0u;
        bool retireFromOverlay     = false;

        void ReplaceRoot()
        {
            replacementAddress = replacementRoot.get();
            host->SetRoot(std::move(replacementRoot));
        }
    };
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class RetiringQueryChild final : public Control
    {
    public:
        using Control::HitTest;
        using Control::HitTestOverlay;
        explicit RetiringQueryChild(QueryState& state) noexcept : _state(&state)
        {
        }

        void Paint(ControlHost& /*host*/) const override
        {
        }

    protected:
        Control* HitTest(D2D1_POINT_2F /*point*/) override
        {
            QueryState* const state = _state;
            ++state->hitTestCalls;
            state->ReplaceRoot();
            return this;
        }

        Control* HitTestOverlay(D2D1_POINT_2F /*point*/) override
        {
            QueryState* const state = _state;
            ++state->overlayHitTestCalls;
            if (! state->retireFromOverlay)
                return nullptr;
            state->ReplaceRoot();
            return this;
        }

    private:
        QueryState* _state = nullptr;
    };
#pragma warning(pop)

    // The ordinary child query retires the ScrollPanel while UpdateInnerHover is resolving a hit.
    {
        WindowHost host;
        QueryState state;
        state.host            = &host;
        state.replacementRoot = std::make_unique<Panel>();
        auto root             = std::make_unique<Panel>();
        auto* scroll          = root->AddChild<ScrollPanel>();
        scroll->AddChild<RetiringQueryChild>(state);
        host.SetRoot(std::move(root));
        host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 100.0f, 80.0f));
        scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 100.0f, 80.0f));

        Require(scroll->OnMouseMove(host, D2D1::Point2F(5.0f, 5.0f), 0u), "ScrollPanel handles a move whose child query replaces the root");
        Require(host.GetRoot() == state.replacementAddress && state.hitTestCalls == 1u,
                "hover resolution stops after the queried child retires its ScrollPanel");
    }

    // The overlay query returns no dangling container pointer when a child replaces the root from HitTestOverlay.
    {
        WindowHost host;
        QueryState state;
        state.host              = &host;
        state.retireFromOverlay = true;
        state.replacementRoot   = std::make_unique<Panel>();
        auto root               = std::make_unique<Panel>();
        auto* scroll            = root->AddChild<ScrollPanel>();
        scroll->AddChild<RetiringQueryChild>(state);
        host.SetRoot(std::move(root));
        host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 100.0f, 80.0f));
        scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 100.0f, 80.0f));

        Require(scroll->HitTestOverlay(D2D1::Point2F(5.0f, 5.0f)) == nullptr,
                "ScrollPanel overlay hit testing does not return itself after its child retires the owner");
        Require(host.GetRoot() == state.replacementAddress && state.overlayHitTestCalls == 1u,
                "overlay hit testing observes the replacement root after callback retirement");
    }

    // Paint exercises the same callback path with an attached, non-null rendering context and verifies recovery.
    {
        AttachedHostWindow window;
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        window.PumpMessages();
        WindowHost& host = window.Host();
        QueryState state;
        state.host            = &host;
        state.replacementRoot = std::make_unique<Panel>();
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
        class RetiringPaintChild final : public Control
        {
        public:
            explicit RetiringPaintChild(QueryState& state) noexcept : _state(&state)
            {
            }

            void Paint(ControlHost& /*host*/) const override
            {
                QueryState* const state = _state;
                ++state->paintCalls;
                state->ReplaceRoot();
            }

        private:
            QueryState* _state = nullptr;
        };
#pragma warning(pop)

        auto root    = std::make_unique<Panel>();
        auto* scroll = root->AddChild<ScrollPanel>();
        scroll->AddChild<RetiringPaintChild>(state);
        host.SetRoot(std::move(root));
        host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
        scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));

        WindowHostBitmapCapture firstCapture;
        Require(! host.DebugCaptureBitmap(firstCapture), "ScrollPanel root retirement during paint discards the incomplete frame");
        Require(host.GetRoot() == state.replacementAddress && state.paintCalls == 1u, "ScrollPanel paint stops after its child replaces the host root");
        WindowHostBitmapCapture recoveredCapture;
        Require(host.DebugCaptureBitmap(recoveredCapture), "a later capture succeeds after ScrollPanel paint retirement");
    }
}

void TestPageHostCallbacksCanDestroyTheirOwnerSafely()
{
    using namespace DxUi;

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class CallbackPage final : public Panel
    {
    public:
        explicit CallbackPage(std::function<void()> onBounds = {}, std::function<void()> onHidden = {})
            : _onBounds(std::move(onBounds)),
              _onHidden(std::move(onHidden))
        {
        }

    protected:
        void OnBoundsChanged() noexcept override
        {
            std::function<void()> callback = std::move(_onBounds);
            if (callback)
            {
                callback();
            }
        }

        void OnHidden() noexcept override
        {
            std::function<void()> callback = std::move(_onHidden);
            if (callback)
            {
                callback();
            }
        }

    private:
        std::function<void()> _onBounds;
        std::function<void()> _onHidden;
    };
#pragma warning(pop)

    // Incoming bounds are applied before SetPage installs the page. If that callback replaces the host root, the
    // outer SetPage must return without reading the destroyed PageHost or its former host.
    {
        WindowHost host;
        EnableMotionForTest(host);
        auto root      = std::make_unique<Panel>();
        auto* pageHost = root->AddChild<PageHost>();
        pageHost->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
        host.SetRoot(std::move(root));

        auto replacement            = std::make_unique<Panel>();
        Panel* const replacementPtr = replacement.get();
        auto incoming               = std::make_unique<CallbackPage>([&] { host.SetRoot(std::move(replacement)); });
        pageHost->SetPage(std::move(incoming));
        Require(host.GetRoot() == replacementPtr, "incoming page bounds callback replaces the root during PageHost::SetPage");
    }

    // A current page can replace the host root while PageHost propagates OnHidden. The page and PageHost both die
    // during the callback; neither the page loop nor Control::SetVisible may access them afterward.
    {
        WindowHost host;
        auto root      = std::make_unique<Panel>();
        auto* pageHost = root->AddChild<PageHost>();
        pageHost->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
        host.SetRoot(std::move(root));

        auto replacement            = std::make_unique<Panel>();
        Panel* const replacementPtr = replacement.get();
        pageHost->SetPage(std::make_unique<CallbackPage>(std::function<void()>{}, [&] { host.SetRoot(std::move(replacement)); }));
        pageHost->SetVisible(false);
        Require(host.GetRoot() == replacementPtr, "current page hidden callback replaces the root during PageHost propagation");
    }

    // Replacing a page during an active transition intentionally drops the older outgoing page before moving the
    // current page into the outgoing role. The role guard must account for that expected reset.
    {
        WindowHost host;
        EnableMotionForTest(host);
        auto root      = std::make_unique<Panel>();
        auto* pageHost = root->AddChild<PageHost>();
        pageHost->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
        host.SetRoot(std::move(root));

        pageHost->SetPage(std::make_unique<Panel>());
        pageHost->SetPage(std::make_unique<Panel>());
        Require(pageHost->HasActiveTransition(), "second page starts an animated transition");
        auto thirdPage              = std::make_unique<Panel>();
        Control* const thirdPagePtr = thirdPage.get();
        pageHost->SetPage(std::move(thirdPage));
        Require(pageHost->GetPage() == thirdPagePtr, "third page replaces the current page during an active transition");
        Require(pageHost->HasActiveTransition(), "third page keeps its transition active after replacing the prior outgoing page");
    }
}

// Each handler that focuses its own control, given a focus callback that replaces every control, touches the destroyed
// control no further (AddressSanitizer catches a handler that does).
void TestControlsThatFocusThemselvesLeaveAControlTheFocusCallbackDestroyed()
{
    using namespace DxUi;
    const D2D1_RECT_F bounds   = D2D1::RectF(0.0f, 40.0f, 360.0f, 120.0f);
    const D2D1_POINT_2F center = D2D1::Point2F(180.0f, 80.0f);
    const auto add             = [&]<typename TControl, typename... TArgs>(Panel& root, TArgs&&... args) -> TControl*
    {
        auto* control = root.AddChild<TControl>(std::forward<TArgs>(args)...);
        control->SetBounds(bounds);
        return control;
    };

    RequireFocusReplacementLeavesControlAlone("Button press", [&](Panel& root) {
        return add.operator()<Button>(root, L"Pressed");
    }, [&](WindowHost& host, Control& button) { static_cast<void>(button.OnMouseDown(host, center, false, 0u)); });
    RequireFocusReplacementLeavesControlAlone("Button right press", [&](Panel& root) {
        return add.operator()<Button>(root, L"Pressed");
    }, [&](WindowHost& host, Control& button) { static_cast<void>(button.OnMouseDown(host, center, true, 0u)); });
    RequireFocusReplacementLeavesControlAlone("Button invoke", [&](Panel& root) {
        return add.operator()<Button>(root, L"Invoked");
    }, [&](WindowHost& host, Control& button) { static_cast<void>(static_cast<Button&>(button).Invoke(host, true)); });
    RequireFocusReplacementLeavesControlAlone("Toggle mnemonic", [&](Panel& root) {
        return add.operator()<Toggle>(root, L"Toggled");
    }, [&](WindowHost& host, Control& toggle) { static_cast<void>(toggle.OnMnemonic(host)); });
    RequireFocusReplacementLeavesControlAlone("RadioButton mnemonic", [&](Panel& root) {
        return add.operator()<RadioButton>(root, L"Chosen");
    }, [&](WindowHost& host, Control& radio) { static_cast<void>(radio.OnMnemonic(host)); });
    RequireFocusReplacementLeavesControlAlone("PageIndicator press",
                                              [&](Panel& root)
    {
        auto* indicator = root.AddChild<PageIndicator>();
        indicator->SetBounds(D2D1::RectF(0.0f, 40.0f, 200.0f, 40.0f + PageIndicator::kStripHeightDip));
        indicator->SetPageCount(4);
        return indicator;
    },
                                              [&](WindowHost& host, Control& indicator)
    { static_cast<void>(indicator.OnMouseDown(host, static_cast<PageIndicator&>(indicator).DotCenter(2), false, 0u)); });
    RequireFocusReplacementLeavesControlAlone("Slider press", [&](Panel& root) {
        return add.operator()<Slider>(root);
    }, [&](WindowHost& host, Control& slider) { static_cast<void>(slider.OnMouseDown(host, center, false, 0u)); });
    // A swatch takes the focus only where the application made it focusable, as a clickable swatch.
    RequireFocusReplacementLeavesControlAlone("ColorSwatch press",
                                              [&](Panel& root)
    {
        auto* swatch = add.operator()<ColorSwatch>(root, 0xFF2266AAu);
        swatch->SetFocusable(true);
        return swatch;
    },
                                              [&](WindowHost& host, Control& swatch) { static_cast<void>(swatch.OnMouseDown(host, center, false, 0u)); });

    const auto addMenuBar = [&](Panel& root)
    {
        auto* menu = root.AddChild<MenuBar>();
        menu->SetBounds(D2D1::RectF(0.0f, 40.0f, 360.0f, 68.0f));
        menu->SetItems({MenuBarItem{.text = L"File", .mnemonic = L'F', .enabled = true}, MenuBarItem{.text = L"Edit", .mnemonic = L'E', .enabled = true}});
        menu->SetOnOpenItem([](size_t, POINT, bool) {});
        return menu;
    };
    RequireFocusReplacementLeavesControlAlone("MenuBar press",
                                              addMenuBar,
                                              [&](WindowHost& host, Control& menu)
    {
        RECT itemPx{};
        Require(static_cast<MenuBar&>(menu).TryGetItemScreenRect(host, 1u, itemPx), "MenuBar press: the second item has a rectangle");
        const D2D1_POINT_2F item = D2D1::Point2F(static_cast<float>(itemPx.left + itemPx.right) * 0.5f, 54.0f);
        static_cast<void>(menu.OnMouseDown(host, item, false, 0u));
    });
    RequireFocusReplacementLeavesControlAlone(
        "MenuBar mnemonic", addMenuBar, [&](WindowHost& host, Control& menu) { static_cast<void>(static_cast<MenuBar&>(menu).ActivateMnemonic(host, L'E')); });

    const auto addTabs = [&](Panel& root)
    {
        auto* tabs = root.AddChild<TabControl>();
        tabs->SetBounds(D2D1::RectF(0.0f, 40.0f, 640.0f, 220.0f));
        tabs->AddTab<Button>(L"Alpha", L"Alpha content");
        tabs->AddTab<Button>(L"Bravo", L"Bravo content");
        tabs->SetTabClosable(0u, true);
        return tabs;
    };
    const auto centerOf = [](const D2D1_RECT_F& rect) { return D2D1::Point2F((rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f); };
    RequireFocusReplacementLeavesControlAlone("TabControl tab press", addTabs, [&](WindowHost& host, Control& tabs) {
        static_cast<void>(tabs.OnMouseDown(host, centerOf(static_cast<TabControl&>(tabs).DebugGetTabRect(1u)), false, 0u));
    });
    RequireFocusReplacementLeavesControlAlone("TabControl close press", addTabs, [&](WindowHost& host, Control& tabs) {
        static_cast<void>(tabs.OnMouseDown(host, centerOf(static_cast<TabControl&>(tabs).DebugGetCloseButtonRect(0u)), false, 0u));
    });
    RequireFocusReplacementLeavesControlAlone(
        "TabControl End", addTabs, [&](WindowHost& host, Control& tabs) { static_cast<void>(tabs.OnKeyDown(host, VK_END, 0u)); });
    RequireFocusReplacementLeavesControlAlone("TabControl removing the focused tab",
                                              addTabs,
                                              [&](WindowHost& host, Control& tabs)
    {
        // Focus inside the first tab's content: removing that tab moves the focus to the tab control itself.
        auto& tabControl = static_cast<TabControl&>(tabs);
        host.SetFocusControl(tabControl.GetChildren()[0].get());
        tabControl.RemoveTab(0u);
    });
}

void TestMutableCallbackCaptureStatePersistsForControlAndButton()
{
    using namespace DxUi;

    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* button = root->AddChild<Button>(L"Stateful callbacks");
    host.SetRoot(std::move(root));

    std::vector<size_t> contextCounts;
    button->SetOnContextMenu([count = size_t{0u}, &contextCounts](POINT, bool) mutable { contextCounts.push_back(++count); });
    Require(button->OnContextMenu(host, true, {}) && button->OnContextMenu(host, true, {}), "Control dispatches repeated context-menu requests");
    Require(contextCounts == std::vector<size_t>{1u, 2u}, "Control retains mutable context-menu callback state between dispatches");

    std::vector<size_t> invokeCounts;
    button->SetAccessibleInvoke([count = size_t{0u}, &invokeCounts](ControlHost&) mutable { invokeCounts.push_back(++count); });
    Require(button->InvokeAccessible(host) && button->InvokeAccessible(host), "Control dispatches repeated accessible invokes");
    Require(invokeCounts == std::vector<size_t>{1u, 2u}, "Control retains mutable accessible-invoke callback state between dispatches");

    std::vector<size_t> clickCounts;
    button->SetOnClick([count = size_t{0u}, &clickCounts]() mutable { clickCounts.push_back(++count); });
    Require(button->Invoke(host, false) && button->Invoke(host, false), "Button dispatches repeated click invocations");
    Require(clickCounts == std::vector<size_t>{1u, 2u}, "Button retains mutable click callback state between invocations");

    button->SetVariant(ButtonVariant::DropDown);
    std::vector<size_t> dropDownCounts;
    button->SetOnDropDownClick([count = size_t{0u}, &dropDownCounts]() mutable { dropDownCounts.push_back(++count); });
    Require(button->Invoke(host, false) && button->Invoke(host, false), "Drop-down Button dispatches repeated menu requests");
    Require(dropDownCounts == std::vector<size_t>{1u, 2u}, "Drop-down Button retains mutable callback state between invocations");
}

void TestMutableCallbackCaptureStatePersistsForToggleAndColorSwatch()
{
    using namespace DxUi;

    WindowHost host;
    Toggle toggle(L"Toggle");
    std::vector<std::pair<size_t, bool>> toggleStates;
    toggle.SetOnToggled([count = size_t{0u}, &toggleStates](bool checked) mutable { toggleStates.emplace_back(++count, checked); });
    Require(toggle.OnKeyDown(host, VK_SPACE, 0u) && toggle.OnKeyDown(host, VK_SPACE, 0u), "Toggle handles repeated Space activation");
    Require(toggleStates == std::vector<std::pair<size_t, bool>>{{1u, true}, {2u, false}}, "Toggle retains mutable OnToggled state across activations");

    ColorSwatch swatch(0xFF336699u);
    std::vector<size_t> clickCounts;
    swatch.SetOnClick([count = size_t{0u}, &clickCounts]() mutable { clickCounts.push_back(++count); });
    Require(swatch.OnKeyDown(host, VK_SPACE, 0u) && swatch.OnKeyDown(host, VK_SPACE, 0u), "ColorSwatch handles repeated keyboard activation");
    Require(clickCounts == std::vector<size_t>{1u, 2u}, "ColorSwatch retains mutable click callback state between activations");
}

void TestStackPanelLayoutStopsAfterChildCallbacksRetireItsTree()
{
    using namespace DxUi;

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626)
    struct State final
    {
        WindowHost* host  = nullptr;
        StackPanel* stack = nullptr;
        std::unique_ptr<Panel> replacementRoot;
        Panel* replacementAddress   = nullptr;
        bool replaceRoot            = false;
        bool changeGapOnFirstBounds = false;
        bool reflowOnFirstBounds    = false;
        bool firstCallbackArmed     = true;
        size_t firstBoundsCalls     = 0u;
        size_t siblingBoundsCalls   = 0u;

        void RetireOwner()
        {
            if (replaceRoot)
            {
                replacementAddress = replacementRoot.get();
                host->SetRoot(std::move(replacementRoot));
            }
            else
            {
                stack->ClearChildren();
            }
        }
    };
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class LayoutCallbackChild final : public Control
    {
    public:
        LayoutCallbackChild(State& state, bool retiresOwner) noexcept : _state(&state), _retiresOwner(retiresOwner)
        {
        }

        void Paint(ControlHost& /*host*/) const override
        {
        }

    protected:
        void OnBoundsChanged() noexcept override
        {
            State* const state = _state;
            if (_retiresOwner)
            {
                ++state->firstBoundsCalls;
                if (state->changeGapOnFirstBounds)
                {
                    if (state->firstCallbackArmed)
                    {
                        state->firstCallbackArmed = false;
                        state->stack->SetGap(12.0f);
                    }
                }
                else if (state->reflowOnFirstBounds)
                {
                    if (state->firstCallbackArmed)
                    {
                        state->firstCallbackArmed = false;
                        state->stack->SetOrientation(StackOrientation::Horizontal);
                        state->stack->SetFlowDirection(FlowDirection::RightToLeft);
                    }
                }
                else
                {
                    state->RetireOwner();
                }
            }
            else
            {
                ++state->siblingBoundsCalls;
            }
        }

    private:
        State* _state      = nullptr;
        bool _retiresOwner = false;
    };
#pragma warning(pop)

    for (const bool replaceRoot : {false, true})
    {
        State state;
        state.replaceRoot     = replaceRoot;
        state.replacementRoot = std::make_unique<Panel>();
        WindowHost host;
        state.host               = &host;
        auto root                = std::make_unique<Panel>();
        Panel* const rootAddress = root.get();
        auto* stack              = root->AddChild<StackPanel>();
        state.stack              = stack;
        Control* const first     = stack->AddChild<LayoutCallbackChild>(state, true);
        Control* const second    = stack->AddChild<LayoutCallbackChild>(state, false);
        stack->SetChildExtent(first, 20.0f);
        stack->SetChildExtent(second, 20.0f);
        host.SetRoot(std::move(root));
        host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 100.0f));
        stack->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 80.0f));

        stack->ApplyLayout();

        Require(state.firstBoundsCalls == 1u, "the first child bounds callback runs once during StackPanel layout");
        Require(state.siblingBoundsCalls == 0u, "the outer layout never applies stale bounds to a sibling after reentrant retirement");
        if (replaceRoot)
        {
            Require(host.GetRoot() == state.replacementAddress, "the replacement root survives StackPanel layout retirement");
        }
        else
        {
            Require(host.GetRoot() == rootAddress && stack->GetLogicalChildCount() == 0u,
                    "clearing children during layout leaves the StackPanel alive and empty");
        }
    }

    // A layout setting changed by the first child's bounds callback invalidates the captured geometry. The outer
    // pass stops before writing a sibling from its stale layout inputs.
    {
        State state;
        state.changeGapOnFirstBounds = true;
        WindowHost host;
        state.host            = &host;
        auto root             = std::make_unique<Panel>();
        auto* stack           = root->AddChild<StackPanel>();
        state.stack           = stack;
        Control* const first  = stack->AddChild<LayoutCallbackChild>(state, true);
        Control* const second = stack->AddChild<LayoutCallbackChild>(state, false);
        stack->SetChildExtent(first, 20.0f);
        stack->SetChildExtent(second, 20.0f);
        host.SetRoot(std::move(root));
        host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 100.0f));
        stack->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 80.0f));

        stack->ApplyLayout();

        Require(state.firstBoundsCalls == 1u && stack->GetGap() == 12.0f, "the first child can change the StackPanel gap during its bounds callback");
        Require(state.siblingBoundsCalls == 0u && second->GetBounds().bottom == 0.0f, "the stale outer pass leaves later children for the new layout inputs");
    }

    // A flow change triggers a nested layout. The outer vertical pass must not overwrite the horizontal RTL result.
    {
        State state;
        state.reflowOnFirstBounds = true;
        WindowHost host;
        state.host            = &host;
        auto root             = std::make_unique<Panel>();
        auto* stack           = root->AddChild<StackPanel>();
        state.stack           = stack;
        Control* const first  = stack->AddChild<LayoutCallbackChild>(state, true);
        Control* const second = stack->AddChild<LayoutCallbackChild>(state, false);
        stack->SetChildExtent(first, 20.0f);
        stack->SetChildExtent(second, 20.0f);
        stack->SetGap(12.0f);
        host.SetRoot(std::move(root));
        host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 100.0f));
        stack->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 80.0f));

        stack->ApplyLayout();

        const D2D1_RECT_F secondBounds = second->GetBounds();
        Require(stack->GetOrientation() == StackOrientation::Horizontal && stack->GetFlowDirection() == FlowDirection::RightToLeft,
                "the first child's callback can start a nested RTL horizontal layout");
        Require(state.siblingBoundsCalls == 1u && secondBounds.left == 188.0f && secondBounds.right == 208.0f,
                "the nested layout completes once and the stale outer pass does not overwrite its sibling bounds");
    }
}

void TestMutableCallbackCaptureStatePersistsForScrollPanel()
{
    DxUi::ScrollPanel scroll;
    scroll.SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 100.0f));
    scroll.SetContentHeight(500.0f);

    std::vector<size_t> callbackCounts;
    scroll.SetOnScrollChanged([count = size_t{0u}, &callbackCounts](float) mutable { callbackCounts.push_back(++count); });
    scroll.SetScrollOffset(20.0f);
    scroll.SetScrollOffset(40.0f);
    Require(callbackCounts == std::vector<size_t>{1u, 2u}, "ScrollPanel retains mutable callback state across offset changes");
}

// A new corner radius repaints the card: one invalidation, and the corner of the card's frame on WARP shows what lies
// behind the rounded corner instead of the card's fill. Setting the same radius again repaints nothing.
void TestCardPanelCornerRadiusChangeRepaintsTheCorner()
{
    using namespace DxUi;
    AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true);
    auto root  = std::make_unique<Panel>();
    auto* card = root->AddChild<CardPanel>();
    card->SetBounds(D2D1::RectF(20.0f, 20.0f, 140.0f, 100.0f));
    card->SetCornerRadius(0.0f);
    window.Host().SetRoot(std::move(root));
    window.Host().GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 140.0f));

    const auto cornerPixel = [&](const WindowHostBitmapCapture& capture)
    {
        // Two DIPs inside the card's top-left corner: inside a square card, outside a 16 DIP rounded one.
        const auto x = static_cast<UINT>(std::lround(window.Host().DipsToPixels(22.0f)));
        const auto y = static_cast<UINT>(std::lround(window.Host().DipsToPixels(22.0f)));
        Require(x < capture.widthPx && y < capture.heightPx, "the corner sample lies inside the captured frame");
        const size_t offset = (static_cast<size_t>(y) * capture.widthPx + x) * 4u;
        return std::array<uint8_t, 4>{
            capture.bgraPixels[offset], capture.bgraPixels[offset + 1u], capture.bgraPixels[offset + 2u], capture.bgraPixels[offset + 3u]};
    };

    WindowHostBitmapCapture square;
    Require(window.Host().DebugCaptureBitmap(square, true), "the square card's frame is captured");
    const uint64_t invalidationsBefore = window.Host().DebugGetInvalidateCount();
    card->SetCornerRadius(16.0f);
    Require(window.Host().DebugGetInvalidateCount() == invalidationsBefore + 1u, "a new corner radius invalidates the card once");
    WindowHostBitmapCapture rounded;
    Require(window.Host().DebugCaptureBitmap(rounded, true), "the rounded card's frame is captured");
    Require(cornerPixel(rounded) != cornerPixel(square), "the rounded corner changes the pixels at the card's corner");

    const uint64_t invalidationsAfter = window.Host().DebugGetInvalidateCount();
    card->SetCornerRadius(16.0f);
    Require(window.Host().DebugGetInvalidateCount() == invalidationsAfter, "setting the same corner radius again invalidates nothing");
}

void TestStatusStripLeadingElisionCutsAtGraphemeBoundaryWithOneLayout()
{
    using namespace DxUi;
    ControlHost host;
    Require(host.GetWriteFactory() != nullptr, "status strip elision fixture has a DirectWrite factory");
    std::wstring combining, emoji;
    for (unsigned repeat = 0u; repeat < 24u; ++repeat)
    {
        combining += L"e\u0301\u0323a\u0300";
        emoji += L"\U0001f469\u200d\U0001f4bb\U0001f468\u200d\U0001f469\u200d\U0001f467";
    }
    combining += L" tail";
    emoji += L" tail";
    size_t elided = 0u;
    for (const std::wstring& text : {combining, emoji})
    {
        std::vector<size_t> boundaries(1u, 0u);
        while (boundaries.back() < text.size())
            boundaries.push_back(FindNextTextElementBoundary(text, boundaries.back()));
        for (float width = 24.0f; width <= 360.0f; width += 3.0f)
        {
            const auto layoutsBefore  = testSingleLineMeasureLayoutCreations;
            const std::wstring result = StatusStrip::DebugElideLeadingForWidth(&host, text, FontRole::Small, width, 22.0f);
            Require(testSingleLineMeasureLayoutCreations - layoutsBefore == 1u, "status strip leading elision creates exactly one layout");
            if (result == text)
                continue;
            ++elided;
            Require(result.starts_with(L"...") && text.ends_with(std::wstring_view(result).substr(3u)), "leading elision keeps an exact suffix after dots");
            const size_t cut = text.size() - (result.size() - 3u);
            Require(std::binary_search(boundaries.begin(), boundaries.end(), cut), "leading elision never starts inside a grapheme cluster");
        }
    }
    Require(elided > 40u, "the elision sweep exercises clipped widths for both scripts");
}

void TestLabelPaintSurvivesUnavailableFormatAndBrush()
{
    using namespace DxUi;
    {
        ControlHost unattached;
        Label plain(L"Plain unattached");
        plain.SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 32.0f));
        Label mnemonic(L"&Mnemonic");
        mnemonic.SetMnemonic(L'M');
        mnemonic.SetBounds(D2D1::RectF(0.0f, 36.0f, 180.0f, 68.0f));
        plain.Paint(unattached);
        mnemonic.Paint(unattached);
    }

    NativeWorkTests::CountingWrappers wrappers;
    AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true);
    auto root      = std::make_unique<Panel>();
    auto* plain    = root->AddChild<Label>(L"Hello fallback");
    auto* mnemonic = root->AddChild<Label>(L"&Action");
    plain->SetBounds(D2D1::RectF(8.0f, 8.0f, 180.0f, 36.0f));
    mnemonic->SetMnemonic(L'A');
    mnemonic->SetBounds(D2D1::RectF(8.0f, 44.0f, 180.0f, 72.0f));
    LabelTypography typo;
    typo.fontSizeDip = 14.0f;
    mnemonic->SetTypographyOverride(typo);
    window.Host().SetRoot(std::move(root));
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages();
    SendMessageW(window.Hwnd(), WM_PAINT, 0, 0);
    window.PumpMessages();

    // Unavailable format + unavailable brush must omit cleanly without FailContract.
    for (size_t i = 0u; i < wrappers.writeFactoryCount; ++i)
        wrappers.writeFactories[i]->formatFailure = E_FAIL;
    plain->SetFlowDirection(FlowDirection::RightToLeft);
    plain->SetMultiline(true);
    window.Host().DebugSetForceNullSolidBrushes(true);
    window.Host().Invalidate();
    SendMessageW(window.Hwnd(), WM_PAINT, 0, 0);
    window.PumpMessages();

    for (size_t i = 0u; i < wrappers.writeFactoryCount; ++i)
        wrappers.writeFactories[i]->formatFailure = S_OK;
    window.Host().DebugSetForceNullSolidBrushes(false);
    const size_t rendersBeforeRecovery = window.Host().DebugGetRenderCount();
    window.Host().Invalidate();
    SendMessageW(window.Hwnd(), WM_PAINT, 0, 0);
    window.PumpMessages();
    Require(window.Host().DebugGetRenderCount() > rendersBeforeRecovery, "DX-05 Label::Paint recovers cleanly after unavailable format and brush");
    window.Host().SetRoot(nullptr);
}

void TestTabControlDragReorderClearsPreDragPressState()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* tabs = root->AddChild<TabControl>();
    tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 180.0f));
    tabs->AddTab<Panel>(L"Alpha");
    tabs->AddTab<Panel>(L"Bravo");
    tabs->AddTab<Panel>(L"Charlie");
    root->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 180.0f));
    host.SetRoot(std::move(root));
    tabs->SetSelectedIndex(2u);

    size_t selectionChanges = 0u;
    tabs->SetOnSelectionChanged([&](size_t) noexcept { ++selectionChanges; });

    const D2D1_RECT_F first  = tabs->DebugGetTabRect(0u);
    const D2D1_RECT_F second = tabs->DebugGetTabRect(1u);
    const float y            = (first.top + first.bottom) * 0.5f;
    const D2D1_POINT_2F from = D2D1::Point2F((first.left + first.right) * 0.5f, y);
    const D2D1_POINT_2F over = D2D1::Point2F(second.right - 2.0f, y);

    Require(tabs->OnMouseDown(host, from, false, 0u) && selectionChanges == 1u && tabs->GetSelectedIndex() == 0u, "pressing tab 0 selects Alpha once");
    Require(tabs->OnMouseMove(host, over, 0u), "dragging across tab 1 midpoint moves Alpha's slot past Bravo");
    // W5.9: the order changes at the drop; during the drag Alpha keeps its index and the selection.
    Require(tabs->GetTabTitle(0u) == L"Alpha" && tabs->GetSelectedIndex() == 0u && tabs->DebugGetTabRect(0u).left > tabs->DebugGetTabRect(1u).left,
            "Alpha is shown in slot 1, keeps its index and remains selected until the drop");

    // Releasing inside slot 0's place (which now shows Bravo) drops Alpha in slot 1 and must NOT re-select the pre-drag pressed
    // slot 0.
    static_cast<void>(tabs->OnMouseUp(host, from, false, 0u));
    Require(tabs->GetSelectedIndex() == 1u && tabs->GetTabTitle(1u) == L"Alpha" && selectionChanges == 1u,
            "DXUI-SM-07 drag reorder clears pre-drag press state before release");
}

} // namespace

void RunControlTests()
{
    DXUI_RUN_TEST(TestMenuPopupDiscoveryRejectsHiddenInitializationWindows);
    DXUI_RUN_TEST(TestStatusStripLeadingElisionCutsAtGraphemeBoundaryWithOneLayout);
    DXUI_RUN_TEST(TestPhysicalCursorReadbackWaitIsBoundedAndExact);
    DXUI_RUN_TEST(TestExtractedRadioDoesNotUseItsFormerGroup);
    DXUI_RUN_TEST(TestCardPanelCornerRadiusChangeRepaintsTheCorner);
    RunMenuPopupRowsTests();
    RunIntrinsicLayoutTests();
    RunLayoutScopeTests();
    RunLayoutScopeFailureTests();
    RunLayoutScopeCallbackTests();
    RunLayoutScopeCallbackTwinTests();
    RunLayoutScopeTreeChangeTests();
    RunPreparationPassInvalidationTests();
    RunFormLayoutTests();
    DXUI_RUN_TEST(TestLocalizedActionLayout);
    DXUI_RUN_TEST(TestPanelTakeChildPreservesInheritanceAndReparentsSafely);
    DXUI_RUN_TEST(TestPanelCompactChildrenClosesTheSlotsTakeChildLeft);
    DXUI_RUN_TEST(TestPanelTakeChildRevalidatesAfterFocusRetirement);
    DXUI_RUN_TEST(TestTabTakeChildKeepsMetadataAndSelectionCoherent);
    DXUI_RUN_TEST(TestChildAndTabExtractionPreservesReentrantHostTransfer);
    DXUI_RUN_TEST(TestChildAndTabExtractionPreservesReentrantFocusRestoration);
    DXUI_RUN_TEST(TestChildAndTabExtractionPreservesReentrantCaptureRestoration);
    DXUI_RUN_TEST(TestChildAndTabExtractionPreservesFocusChosenDuringCaptureCancellation);
    DXUI_RUN_TEST(TestChildAndTabExtractionCancelLiveSliderDrafts);
    DXUI_RUN_TEST(TestPanelExtractionRevalidatesAfterCaptureCancellationRetiresOwner);
    DXUI_RUN_TEST(TestPanelOverlayDismissalCanRetireItsOwner);
    DXUI_RUN_TEST(TestScrollPanelOverlayDismissalCanRetireItsOwner);
    DXUI_RUN_TEST(TestMeasuredActionsFailureAndDirectionContracts);
    DXUI_RUN_TEST(TestScrollPanelChildCallbacksCanClearChildrenSafely);
    DXUI_RUN_TEST(TestPanelLegacyDetachNotificationCall);
    DXUI_RUN_TEST(TestScrollPanelPreservesHoverWhenNestedExtractionIsRefused);
    DXUI_RUN_TEST(TestScrollPanelCommittedHoverCallbackCanRetireHostRoot);
    DXUI_RUN_TEST(TestScrollPanelHoverDepartureStopsAfterHostRebinding);
    DXUI_RUN_TEST(TestScrollPanelEndsHoverOfARowTakenFromIt);
    DXUI_RUN_TEST(TestScrollPanelEndsTheGestureOfAPressedRowTakenFromIt);
    DXUI_RUN_TEST(TestScrollPanelEndsTheGestureOfANestedRowItsPanelTakes);
    DXUI_RUN_TEST(TestScrollPanelGestureOfAClearedNestedRowReachesNoSibling);
    DXUI_RUN_TEST(TestScrollPanelEndsTheGestureOfARowLeavingAPageOrATab);
    DXUI_RUN_TEST(TestScrollPanelSurvivesACaptureCallbackThatRetiresTheDetachingRow);
    DXUI_RUN_TEST(TestScrollPanelGestureEndsWhenTheCaptureIsReleasedSilently);
    DXUI_RUN_TEST(TestNonFocusableTabControlRemovesAFocusedPage);
    DXUI_RUN_TEST(TestStackPanelExtentsDoNotOutliveTheirChildren);
    DXUI_RUN_TEST(TestPanelCallbacksCanRemoveSiblingsAndDestroyTheirOwner);
    DXUI_RUN_TEST(TestPanelTraversalCallbacksCanRetireOwnerSafely);
    DXUI_RUN_TEST(TestPageHostOutgoingPaintCanReplaceItsPageWithoutLeakingDrawingState);
    DXUI_RUN_TEST(TestPageHostHitTestingRejectsAChildFromAReplacedPage);
    DXUI_RUN_TEST(TestScrollPanelQueriesAndPaintStopAfterRootRetirement);
    DXUI_RUN_TEST(TestMutableCallbackCaptureStatePersistsForControlAndButton);
    DXUI_RUN_TEST(TestMutableCallbackCaptureStatePersistsForToggleAndColorSwatch);
    DXUI_RUN_TEST(TestStackPanelLayoutStopsAfterChildCallbacksRetireItsTree);
    DXUI_RUN_TEST(TestMutableCallbackCaptureStatePersistsForScrollPanel);
    DXUI_RUN_TEST(TestPageHostCallbacksCanDestroyTheirOwnerSafely);
    DXUI_RUN_TEST(TestGroupedGridHeaderClickTogglesCollapsedStateAndRehomesSelection);
    DXUI_RUN_TEST(TestToggleLayoutMetricsReserveTextLaneWhenLabelIsPresent);
    DXUI_RUN_TEST(TestToggleStateLabelsReserveTextLaneWithoutPrimaryLabel);
    DXUI_RUN_TEST(TestToggleStateLabelsFollowCheckedState);
    DXUI_RUN_TEST(TestFocusRingPaintPathsHandleMissingDeviceContext);
    DXUI_RUN_TEST(TestScrollPanelThumbGutterDragThroughWindowHost);
    DXUI_RUN_TEST(TestSliderOldReleaseCannotFinishRestartedDrag);
    DXUI_RUN_TEST(TestSliderReleasePreservesCaptureTransferredByPreview);
    DXUI_RUN_TEST(TestScrollPanelThrowingScrollCallbackIsContained);
    DXUI_RUN_TEST(TestScrollPanelScrollCallbackCanReplaceItsOwnCallable);
    DXUI_RUN_TEST(TestScrollPanelScrollDispatchDoesNotCopyCallbackTargets);
    DXUI_RUN_TEST(TestScrollPanelScrollbarTrackCallbackCanDestroyItsOwner);
    DXUI_RUN_TEST(TestScrollPanelScrollbarDragCallbackCanDestroyItsOwner);
    DXUI_RUN_TEST(TestMenuBarLayoutCacheRecomputesHitRectsAfterLayoutInvalidations);
    DXUI_RUN_TEST(TestTabControlHeaderCacheRecomputesRectsAfterLayoutInvalidations);
    DXUI_RUN_TEST(TestTabControlLayoutRevalidatesPagesAfterCallbacks);
    DXUI_RUN_TEST(TestTabControlBodyDragReleaseOverCloseButtonDoesNotCloseTab);
    DXUI_RUN_TEST(TestTabControlContainsThrowingCallbacks);
    DXUI_RUN_TEST(TestTabControlReorderingPolicyPreservesStableHostIndices);
    DXUI_RUN_TEST(TestTabControlReorderingReportsStableMove);
    DXUI_RUN_TEST(TestTabControlDragPreviewsTheOrderWithoutChangingIt);
    DXUI_RUN_TEST(TestTabControlDragSlotSkipsHiddenTabsAndMirrorsRightToLeft);
    DXUI_RUN_TEST(TestTabControlDropCommitsTheReorderOnce);
    DXUI_RUN_TEST(TestTabControlDragCancelsKeepTheOrder);
    DXUI_RUN_TEST(TestTabControlDragFramesAreQuiet);
    DXUI_RUN_TEST(TestTabControlDragAutoScrollsAnOverflowingStrip);
    DXUI_RUN_TEST(TestTabControlDragReorderClearsPreDragPressState);
    DXUI_RUN_TEST(TestTabControlKeyboardReorderMovesTheSelectedTab);
    DXUI_RUN_TEST(TestTabControlKeyboardReorderSkipsHiddenTabsAndStopsAtTheEnds);
    DXUI_RUN_TEST(TestTabControlKeyboardReorderNeedsTheChordAndReorderingEnabled);
    DXUI_RUN_TEST(TestTabControlKeyboardReorderLeavesADragAlone);
    DXUI_RUN_TEST(TestTabControlKeyboardReorderCallbackMayChangeTheTabs);
    DXUI_RUN_TEST(TestTabControlKeyboardReorderThroughTheWindowHost);
    DXUI_RUN_TEST(TestTabControlKeyboardReorderReadsTheTabsAfterTheHeldPress);
    DXUI_RUN_TEST(TestTabControlKeyboardReorderWithoutASelectionAndOnACloseButton);
    DXUI_RUN_TEST(TestTabControlReorderEndsLetTheApplicationRetireTheTabs);
    DXUI_RUN_TEST(TestTabControlRightClickLeavesATabGestureAlone);
    DXUI_RUN_TEST(TestTabControlDragEndsWhenItsLeftReleaseIsLost);
    DXUI_RUN_TEST(TestTabControlChangesThatEndADragLetTheApplicationRetireTheTabs);
    DXUI_RUN_TEST(TestTabControlChangesThatEndADragReadTheTabsAgain);
    DXUI_RUN_TEST(TestTabControlReleaseActsOnThePressedTabOrOnNothing);
    DXUI_RUN_TEST(TestTabControlReleaseReadsTheTabsAfterItsCaptureMessage);
    DXUI_RUN_TEST(TestTabControlCloseAsksNothingOfAHostTheControlLeft);
    DXUI_RUN_TEST(TestTabControlReleaseDoesNothingOnceItsCaptureMessageHidTheTabs);
    DXUI_RUN_TEST(TestTabControlPressStartsNoGestureOnATabItsCallbackHid);
    DXUI_RUN_TEST(TestTabControlPressReadsTheTabsAfterItsCapture);
    DXUI_RUN_TEST(TestTabControlPressLetsTheApplicationRetireTheTabsAsItCaptures);
    DXUI_RUN_TEST(TestTabControlClosePressEndsWhenItsFocusCallbackHidesTheTabs);
    DXUI_RUN_TEST(TestTabControlPressIsLostToAWindowThatReleasesTheCaptureItLost);
    DXUI_RUN_TEST(TestTabControlPressNamesItsTabAfterTheSelectionCallback);
    DXUI_RUN_TEST(TestTabControlKeyboardReorderLeavesAHostItLeft);
    DXUI_RUN_TEST(TestToggleMouseActivationOnlyFiresToggledCallbackWithUpdatedState);
    DXUI_RUN_TEST(TestToggleMouseActivationCanReplaceRootSafely);
    DXUI_RUN_TEST(TestMenuBarActivationCanReplaceRootSafely);
    DXUI_RUN_TEST(TestControlsThatFocusThemselvesLeaveAControlTheFocusCallbackDestroyed);
    DXUI_RUN_TEST(TestColorSwatchStoresConfiguredArgbAndEmptyState);
    DXUI_RUN_TEST(TestTagPickerWrapsBadgesInsideInputFrame);
    DXUI_RUN_TEST(TestTagPickerSuggestionsTrackSelectedBadges);
    DXUI_RUN_TEST(TestTagPickerClearChildrenCompactsDerivedSlots);
    DXUI_RUN_TEST(TestTagPickerKeyboardNavigationCommitsFilteredSuggestionOnEnter);
    DXUI_RUN_TEST(TestToggleRightClickInvokesContextMenuWithoutChangingState);
    DXUI_RUN_TEST(TestCheckboxRightClickInvokesContextMenuWithoutChangingState);
    DXUI_RUN_TEST(TestControlContextMenuCallbackCanReplaceItsOwnCallable);
    DXUI_RUN_TEST(TestControlAccessibleInvokeCallbackCanDestroyItsOwner);
    DXUI_RUN_TEST(TestControlAccessibleInvokeResultRetainsMutableStateAndReturnsTheCallbackResult);
    DXUI_RUN_TEST(TestColorSwatchKeyboardCallbackCanDestroyItsOwner);
    DXUI_RUN_TEST(TestAccessibleInvokeReplacementCanRetireItsOwnerDuringOldCaptureCleanup);
    DXUI_RUN_TEST(TestPageIndicatorSelectionCallbackCanReplaceItsOwnCallable);
    DXUI_RUN_TEST(TestMnemonicTextIndexUsesExplicitAmpersandMnemonic);
    DXUI_RUN_TEST(TestMnemonicTextIndexTreatsEscapedAmpersandAsLiteralDisplayText);
    DXUI_RUN_TEST(TestGridCheckboxCellClickTogglesThroughDelegate);
    DXUI_RUN_TEST(TestDisabledGridCheckboxCellClickSelectsWithoutTogglingAndInvalidates);
    DXUI_RUN_TEST(TestGridCheckboxCellTextClickDoesNotToggle);
    DXUI_RUN_TEST(TestGridSpaceTogglesActiveCheckboxColumnAcrossRows);
    DXUI_RUN_TEST(TestGridSpaceOnDisabledCheckboxColumnIsHandledWithoutToggling);
    DXUI_RUN_TEST(TestDedicatedCheckboxColumnCentersIndicatorAndToggles);
    DXUI_RUN_TEST(TestToggleMetricsMatchPreferencesWidthBudget);
    DXUI_RUN_TEST(TestMnemonicTextIndexFindsFirstCaseInsensitiveMatch);
    DXUI_RUN_TEST(TestMnemonicTextIndexReturnsNoMatchWhenAbsent);
    DXUI_RUN_TEST(TestLabelPaintSurvivesUnavailableFormatAndBrush);
    DXUI_RUN_TEST(TestThroughputGraphHonorsMotionRainbowAndHighContrastContracts);
}
