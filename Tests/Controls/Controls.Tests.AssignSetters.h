#pragma once
// One way to assign a property (plan W2.10) on a window host: the rows of Support.Tests.AssignSetterRows.h on a WARP WindowHost
// of a non-activating test window, where invalidation and accessibility publication are separate (an embedded view also
// invalidates to publish), so a setter that stopped repainting or stopped publishing fails here. The embedded run is FX5's
// (Embedded.Tests.AssignSetters.h).
#include "Controls.Tests.DxUiTestHelpers.h"
#include "Support.Tests.AssignSetterRows.h"

inline void TestAssignSettersOnWindowHost()
{
    AssignSetterGate::g_require = &Require;
    AttachedHostWindow window(DxUi::WindowHost::PresentationMode::HwndSwapChain, true);
    auto theme          = DxUi::MakeDefaultThemePalette(true);
    theme.reducedMotion = true;
    window.Host().SetTheme(theme);
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    ComplexUiModel model;
    auto root   = std::make_unique<DxUi::Panel>();
    auto* panel = root.get();
    AssignSetterGate::Scene rows;
    rows.root  = panel;
    rows.model = &model;
    for (DxUi::Slider*& slider : rows.sliders)
    {
        slider = panel->AddChild<DxUi::Slider>();
        slider->SetBounds(D2D1::RectF(8, 8, 296, 36));
    }
    rows.progress = panel->AddChild<DxUi::ProgressBar>();
    rows.progress->SetBounds(D2D1::RectF(8, 40, 296, 52));
    rows.group = panel->AddChild<DxUi::RadioButtons>();
    window.Host().SetRoot(std::move(root));
    Require(window.Host().GetRoot() == panel, "the gate's root is the window host's root");
    static_cast<void>(AssignSetterGate::RunRows(rows, panel, false, "window host"));
    window.Host().SetRoot(nullptr);
}

inline void TestAssignEqualityOnControlSuite()
{
    AssignSetterGate::g_require = &Require;
    AssignSetterGate::TestAssignEquality();
}

// F1 of the W2.10 review: a ScrollPanel re-clamps its offset when its viewport grows, whoever sets the content height after it.
// The documented usage (DxUi.h, ScrollPanel) sets the bounds, lays out, then sets the content height, which can be unchanged.
inline void TestScrollPanelResizeReclampsItsOffset()
{
    DxUi::ScrollPanel scroll;
    float reported = -1.0f;
    size_t reports = 0u;
    scroll.SetOnScrollChanged([&](float offset)
    {
        reported = offset;
        ++reports;
    });
    scroll.SetBounds(D2D1::RectF(0, 0, 200, 100));
    scroll.SetContentHeight(300.0f);
    scroll.SetScrollOffset(200.0f);
    Require(scroll.GetScrollOffset() == 200.0f && reports == 1u, "the offset scrolls to the end of a 300 DIP content in a 100 DIP viewport");
    scroll.SetBounds(D2D1::RectF(0, 0, 200, 250));
    Require(scroll.GetScrollOffset() == 50.0f, "a taller viewport re-clamps the offset to the new extent by itself");
    Require(reports == 2u && reported == 50.0f, "the re-clamped offset is reported");
    DxUi::Detail::WorkCounterScope work;
    scroll.SetContentHeight(300.0f);
    Require(scroll.GetScrollOffset() == 50.0f && reports == 2u && work.Delta().frame.invalidations == 0u, "an unchanged content height is no change");
    scroll.SetBounds(D2D1::RectF(0, 0, 200, 400));
    Require(scroll.GetScrollOffset() == 0.0f && reports == 3u, "a viewport taller than the content scrolls to the top");
    scroll.SetBounds(D2D1::RectF(0, 0, 300, 400));
    Require(reports == 3u, "a resize that leaves the offset in range reports nothing");
}

inline void TestAssignSettersRejectNonFiniteInputs()
{
    const float nanValue    = std::numeric_limits<float>::quiet_NaN();
    const float posInfValue = std::numeric_limits<float>::infinity();
    const float negInfValue = -std::numeric_limits<float>::infinity();
    const float maxFloat    = (std::numeric_limits<float>::max)();

    {
        DxUi::ControlHost host;
        auto root    = std::make_unique<DxUi::Panel>();
        auto* scroll = root->AddChild<DxUi::ScrollPanel>();
        scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 100.0f));
        scroll->SetContentHeight(400.0f);
        scroll->SetScrollOffset(120.0f);
        scroll->SetScrollStepDip(24.0f);
        host.SetRoot(std::move(root));

        size_t reports = 0u;
        scroll->SetOnScrollChanged([&](float) { ++reports; });

        const DxUi::Detail::WorkCounterScope scope;
        for (const float bad : {nanValue, posInfValue, negInfValue})
        {
            scroll->SetContentHeight(bad);
            Require(scroll->GetContentHeight() == 400.0f && scroll->GetScrollOffset() == 120.0f,
                    "DX-05 ScrollPanel::SetContentHeight ignores non-finite values");
            scroll->SetScrollOffset(bad);
            Require(scroll->GetScrollOffset() == 120.0f && reports == 0u, "DX-05 ScrollPanel::SetScrollOffset ignores non-finite values");
            scroll->SetScrollStepDip(bad);
        }
        Require(scope.Delta().frame.invalidations == 0u, "DX-05 non-finite ScrollPanel setters trigger zero invalidations");

        scroll->SetContentHeight(maxFloat);
        Require(std::isfinite(scroll->GetContentHeight()) && scroll->GetContentHeight() >= 400.0f,
                "DX-05 ScrollPanel::SetContentHeight remains finite at FLT_MAX");
        scroll->SetScrollOffset(maxFloat);
        Require(std::isfinite(scroll->GetScrollOffset()) && scroll->GetScrollOffset() > 120.0f, "DX-05 ScrollPanel::SetScrollOffset clamps FLT_MAX cleanly");
    }

    {
        DxUi::ControlHost host;
        auto root      = std::make_unique<DxUi::Panel>();
        auto* card     = root->AddChild<DxUi::CardPanel>();
        auto* progress = root->AddChild<DxUi::ProgressBar>();
        auto* stack    = root->AddChild<DxUi::StackPanel>();
        auto* child    = stack->AddChild<DxUi::Label>(L"Item");
        auto* field    = root->AddChild<DxUi::TextField>(L"Sample");
        stack->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 200.0f));
        card->SetCornerRadius(6.0f);
        progress->SetTrackHeightDip(8.0f);
        progress->SetSegmentedValues(10.0, 20.0, D2D1::ColorF(0.2f, 0.4f, 0.8f, 1.0f));
        stack->SetGap(10.0f);
        stack->SetPadding(4.0f, 5.0f, 6.0f, 7.0f);
        stack->SetChildExtent(child, 32.0f);
        stack->ApplyLayout();
        const D2D1_RECT_F childBefore = child->GetBounds();
        field->SetHorizontalTextPadding(9.0f, 11.0f);
        field->SetVerticalTextPadding(3.0f, 5.0f);
        host.SetRoot(std::move(root));

        const DxUi::Detail::WorkCounterScope scope;
        for (const float bad : {nanValue, posInfValue, negInfValue})
        {
            card->SetCornerRadius(bad);
            Require(card->GetCornerRadius() == 6.0f, "DX-05 CardPanel::SetCornerRadius rejects non-finite values");

            progress->SetTrackHeightDip(bad);
            Require(progress->GetTrackHeightDip() == 8.0f, "DX-05 ProgressBar::SetTrackHeightDip rejects non-finite values");
            progress->SetSegmentedValues(static_cast<double>(bad), 20.0, D2D1::ColorF(0.2f, 0.4f, 0.8f, 1.0f));
            progress->SetSegmentedValues(10.0, static_cast<double>(bad), D2D1::ColorF(0.2f, 0.4f, 0.8f, 1.0f));
            Require(progress->HasSegmentedValues(), "DX-05 ProgressBar::SetSegmentedValues rejects non-finite values");

            stack->SetGap(bad);
            Require(stack->GetGap() == 10.0f, "DX-05 StackPanel::SetGap rejects non-finite values");
            stack->SetPadding(bad, 5.0f, 6.0f, 7.0f);
            stack->SetChildExtent(child, bad);

            field->SetHorizontalTextPadding(bad, 11.0f);
            field->SetVerticalTextPadding(3.0f, bad);
        }
        stack->ApplyLayout();
        const D2D1_RECT_F childAfter = child->GetBounds();
        Require(childAfter.left == childBefore.left && childAfter.top == childBefore.top && childAfter.right == childBefore.right &&
                    childAfter.bottom == childBefore.bottom,
                "DX-05 StackPanel::SetPadding and SetChildExtent reject non-finite values");
        Require(scope.Delta().frame.invalidations == 0u, "DX-05 non-finite setters across controls trigger zero invalidations");
    }
}
