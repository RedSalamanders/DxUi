#pragma once
// W5.3 part B: pointer positions under render effects, the same scenes for both hosts (Specs/UI/UI_ControlsAndLayout.md,
// "Render effects"). A port gives the scene's root panel (its bounds at least 320 x 200 DIP, origin 0, 0) and delivers one
// pointer action at a point in DIPs as the host's own input path does; `Settle` lays out and paints what is pending.
#include "DxUi/DxUi.h"
#include "DxUi/Embedded.h"

#include <cmath>
#include <functional>
#include <string>

namespace RenderEffectsInputTest
{
struct Outcome
{
    bool passed = false;
    std::string detail;
};

// A control that records the position of every callback (the coordinates the host delivered).
class PositionProbe final : public DxUi::Control
{
public:
    PositionProbe()                                = default;
    PositionProbe(const PositionProbe&)            = delete;
    PositionProbe& operator=(const PositionProbe&) = delete;
    PositionProbe(PositionProbe&&)                 = delete;
    PositionProbe& operator=(PositionProbe&&)      = delete;
    ~PositionProbe() override                      = default;
    void Paint(DxUi::ControlHost&) const override
    {
    }
    bool OnMouseDown(DxUi::ControlHost&, D2D1_POINT_2F point, bool, UINT) override
    {
        ++downs;
        last = point;
        return true;
    }
    bool OnMouseMove(DxUi::ControlHost&, D2D1_POINT_2F point, UINT) override
    {
        ++moves;
        last = point;
        return true;
    }
    bool OnMouseUp(DxUi::ControlHost&, D2D1_POINT_2F point, bool, UINT) override
    {
        ++ups;
        last = point;
        return true;
    }
    bool OnMouseWheel(DxUi::ControlHost&, D2D1_POINT_2F point, float, UINT) override
    {
        ++wheels;
        last = point;
        return true;
    }
    size_t downs  = 0u;
    size_t moves  = 0u;
    size_t ups    = 0u;
    size_t wheels = 0u;
    D2D1_POINT_2F last{-1.0f, -1.0f};
};

[[nodiscard]] inline bool Near(float a, float b) noexcept
{
    return a - b < 0.75f && b - a < 0.75f;
}

template <typename Port> void Click(Port& port, float x, float y)
{
    port.Pointer(DxUi::PointerAction::Move, x, y);
    port.Pointer(DxUi::PointerAction::Down, x, y);
    port.Pointer(DxUi::PointerAction::Up, x, y);
}

// A Button translated by (180, 0) is clicked where it is shown.
template <typename Port> Outcome TranslatedButtonClicks(Port& port)
{
    auto* button = port.Root().template AddChild<DxUi::Button>(L"Moved");
    button->SetBounds(D2D1::RectF(20.0f, 20.0f, 100.0f, 50.0f));
    size_t clicks = 0u;
    button->SetOnClick([&clicks] { ++clicks; });
    button->SetRenderTransform(D2D1::Matrix3x2F::Translation(180.0f, 0.0f));
    port.Settle();
    Click(port, 240.0f, 35.0f);
    port.Root().ClearChildren();
    return {clicks == 1u, "clicks " + std::to_string(clicks)};
}

// The outer ring of a Button scaled 2 about its centre (shown 90,105 - 210,165) clicks.
template <typename Port> Outcome ScaledButtonRingClicks(Port& port)
{
    auto* button = port.Root().template AddChild<DxUi::Button>(L"Scaled");
    button->SetBounds(D2D1::RectF(120.0f, 120.0f, 180.0f, 150.0f));
    size_t clicks = 0u;
    button->SetOnClick([&clicks] { ++clicks; });
    button->SetRenderTransform(D2D1::Matrix3x2F::Scale(2.0f, 2.0f));
    port.Settle();
    Click(port, 96.0f, 110.0f);
    port.Root().ClearChildren();
    return {clicks == 1u, "clicks " + std::to_string(clicks)};
}

// A Slider in a panel scaled 0.5 about the panel's centre: dragged from its left end to where its right end is shown, while
// captured, it reaches its maximum. The positions it receives are its own (unscaled) ones.
template <typename Port> Outcome SliderUnderScaledParentFollows(Port& port)
{
    DxUi::Panel* parent = port.Root().template AddChild<DxUi::Panel>();
    parent->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
    auto* slider = parent->AddChild<DxUi::Slider>();
    slider->SetBounds(D2D1::RectF(20.0f, 80.0f, 300.0f, 120.0f));
    slider->SetMinimum(0.0);
    slider->SetMaximum(100.0);
    slider->SetValue(0.0);
    parent->SetRenderTransform(D2D1::Matrix3x2F::Scale(0.5f, 0.5f));
    port.Settle();
    const D2D1_RECT_F thumb = slider->DebugGetThumbRect();
    // Shown: p' = (p - c) * 0.5 + c, c = (160, 100).
    const auto shown          = [](float x, float y) { return D2D1::Point2F((x - 160.0f) * 0.5f + 160.0f, (y - 100.0f) * 0.5f + 100.0f); };
    const D2D1_POINT_2F press = shown((thumb.left + thumb.right) * 0.5f, (thumb.top + thumb.bottom) * 0.5f);
    const D2D1_POINT_2F end   = shown(300.0f, 100.0f);
    port.Pointer(DxUi::PointerAction::Move, press.x, press.y);
    port.Pointer(DxUi::PointerAction::Down, press.x, press.y);
    port.Pointer(DxUi::PointerAction::Move, (press.x + end.x) * 0.5f, end.y);
    port.Pointer(DxUi::PointerAction::Move, end.x, end.y);
    const double atEnd = slider->GetValue();
    // Past the shown track (outside the slider): the captured drag still gets its own coordinates, clamped at the maximum.
    port.Pointer(DxUi::PointerAction::Move, end.x + 40.0f, end.y);
    port.Pointer(DxUi::PointerAction::Up, end.x + 40.0f, end.y);
    const double released = slider->GetValue();
    port.Root().ClearChildren();
    return {atEnd > 97.0 && released > 99.0, "value at the shown end " + std::to_string(atEnd) + ", released past it " + std::to_string(released)};
}

// Positions a probe translated by (100, 0) and scaled 2 receives, in its own coordinates, for a press, a move, a wheel and a
// release outside it while it holds the capture; a scale 0 delivers nothing (no NaN).
template <typename Port> Outcome ProbeReceivesItsOwnCoordinates(Port& port)
{
    auto* probe = port.Root().template AddChild<PositionProbe>();
    probe->SetBounds(D2D1::RectF(20.0f, 20.0f, 60.0f, 60.0f)); // centre (40, 40)
    probe->SetRenderTransform(D2D1::Matrix3x2F::Scale(2.0f, 2.0f) * D2D1::Matrix3x2F::Translation(100.0f, 0.0f));
    port.Settle();
    // Shown: p' = (p - c) * 2 + c + (100, 0); own point (30, 50) is shown at (120, 60).
    std::string detail;
    bool passed       = true;
    const auto expect = [&](const char* what, float x, float y)
    {
        const bool ok = Near(probe->last.x, x) && Near(probe->last.y, y);
        passed        = passed && ok;
        detail += std::string(what) + " (" + std::to_string(probe->last.x) + ", " + std::to_string(probe->last.y) + ") ";
    };
    port.Pointer(DxUi::PointerAction::Move, 120.0f, 60.0f);
    expect("hover", 30.0f, 50.0f);
    port.Pointer(DxUi::PointerAction::Down, 120.0f, 60.0f);
    expect("press", 30.0f, 50.0f);
    port.Pointer(DxUi::PointerAction::Move, 240.0f, 100.0f); // outside it, captured: own (90, 70)
    expect("captured move", 90.0f, 70.0f);
    port.Pointer(DxUi::PointerAction::Up, 240.0f, 100.0f);
    expect("release", 90.0f, 70.0f);
    port.Pointer(DxUi::PointerAction::Wheel, 110.0f, 40.0f); // own (25, 40)
    expect("wheel", 25.0f, 40.0f);
    passed = passed && probe->downs == 1u && probe->ups == 1u && probe->wheels == 1u;
    // Captured, then scaled to 0: its moves and release are not delivered (no NaN position).
    port.Pointer(DxUi::PointerAction::Move, 120.0f, 60.0f);
    port.Pointer(DxUi::PointerAction::Down, 120.0f, 60.0f);
    probe->SetRenderTransform(D2D1::Matrix3x2F::Scale(0.0f, 0.0f));
    const size_t movesBefore = probe->moves;
    port.Pointer(DxUi::PointerAction::Move, 130.0f, 60.0f);
    port.Pointer(DxUi::PointerAction::Up, 130.0f, 60.0f);
    const bool singular = probe->moves == movesBefore && probe->ups == 1u && std::isfinite(probe->last.x) && std::isfinite(probe->last.y);
    detail += singular ? "singular: nothing delivered" : "singular: delivered";
    passed = passed && singular;
    port.Root().ClearChildren();
    return {passed, detail};
}

// M2: a Button scaled 1.3 in a row panel as wide as it is clicked on its edge past the panel's bounds; a Button translated out
// of a ScrollPanel's viewport is not hit where it is drawn (the viewport clips it), and neither is its ScrollPanel there.
template <typename Port> Outcome HitOutsideTheParent(Port& port)
{
    DxUi::Panel* row = port.Root().template AddChild<DxUi::Panel>();
    row->SetBounds(D2D1::RectF(20.0f, 20.0f, 160.0f, 60.0f));
    auto* grown = row->AddChild<DxUi::Button>(L"Grown");
    grown->SetBounds(D2D1::RectF(20.0f, 20.0f, 160.0f, 60.0f)); // centre (90, 40): shown from -1 to 181 wide
    size_t grownClicks = 0u;
    grown->SetOnClick([&grownClicks] { ++grownClicks; });
    grown->SetRenderTransform(D2D1::Matrix3x2F::Scale(1.3f, 1.3f));
    DxUi::ScrollPanel* scroll = port.Root().template AddChild<DxUi::ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(20.0f, 100.0f, 200.0f, 160.0f));
    auto* hidden = scroll->AddChild<DxUi::Button>(L"Hidden");
    hidden->SetBounds(D2D1::RectF(30.0f, 110.0f, 130.0f, 140.0f));
    size_t hiddenClicks = 0u;
    hidden->SetOnClick([&hiddenClicks] { ++hiddenClicks; });
    hidden->SetRenderTransform(D2D1::Matrix3x2F::Translation(0.0f, 70.0f)); // drawn at 180 - 210, below the viewport
    port.Settle();
    Click(port, 174.0f, 40.0f);
    Click(port, 80.0f, 195.0f);
    port.Root().ClearChildren();
    return {grownClicks == 1u && hiddenClicks == 0u,
            "overflowing edge clicks " + std::to_string(grownClicks) + ", outside the viewport clicks " + std::to_string(hiddenClicks)};
}

[[nodiscard]] inline std::string Describe(POINT point)
{
    return "(" + std::to_string(point.x) + ", " + std::to_string(point.y) + ")";
}

// Part C (1): a right click on a Button scaled 2 and translated by (180, 0) opens its context menu at the clicked point in host
// coordinates (the screen point of that DIP), not at the point in the Button's own coordinates the click was delivered as.
template <typename Port> Outcome ContextMenuOpensWhereClicked(Port& port)
{
    auto* button = port.Root().template AddChild<DxUi::Button>(L"Menu");
    button->SetBounds(D2D1::RectF(20.0f, 20.0f, 100.0f, 50.0f)); // centre (60, 35): shown 160 - 320 x 5 - 65
    POINT anchor{-1, -1};
    size_t menus = 0u;
    button->SetOnContextMenu([&anchor, &menus](POINT point, bool)
    {
        anchor = point;
        ++menus;
    });
    button->SetRenderTransform(D2D1::Matrix3x2F::Scale(2.0f, 2.0f) * D2D1::Matrix3x2F::Translation(180.0f, 0.0f));
    port.Settle();
    port.RightClick(250.0f, 40.0f); // own (65, 37.5)
    const POINT expected = port.Host().DipPointToScreenPoint(D2D1::Point2F(250.0f, 40.0f));
    const bool passed    = menus == 1u && anchor.x == expected.x && anchor.y == expected.y;
    port.Root().ClearChildren();
    return {passed, "menus " + std::to_string(menus) + ", anchor " + Describe(anchor) + ", expected " + Describe(expected)};
}

// Part C (2): a keyboard context menu opens at the reading-order start of the control's rectangle as shown: the Button above is
// shown 160 - 320 x 5 - 65, so 16 DIP in from its left edge at its middle, (176, 35).
template <typename Port> Outcome KeyboardMenuOpensAtTheShownRectangle(Port& port)
{
    auto* button = port.Root().template AddChild<DxUi::Button>(L"Menu");
    button->SetBounds(D2D1::RectF(20.0f, 20.0f, 100.0f, 50.0f));
    POINT anchor{-1, -1};
    button->SetOnContextMenu([&anchor](POINT point, bool) { anchor = point; });
    button->SetRenderTransform(D2D1::Matrix3x2F::Scale(2.0f, 2.0f) * D2D1::Matrix3x2F::Translation(180.0f, 0.0f));
    port.Settle();
    const bool opened    = button->OnContextMenu(port.Host(), true, D2D1::Point2F());
    const POINT expected = port.Host().DipPointToScreenPoint(D2D1::Point2F(176.0f, 35.0f));
    const bool passed    = opened && anchor.x == expected.x && anchor.y == expected.y;
    port.Root().ClearChildren();
    return {passed, "anchor " + Describe(anchor) + ", expected " + Describe(expected)};
}
} // namespace RenderEffectsInputTest
