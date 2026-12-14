#pragma once
// W5.3 part B: pointer positions under render effects, the same scenes for both hosts (Specs/UI/UI_ControlsAndLayout.md,
// "Render effects"). A port gives the scene's root panel (its bounds at least 320 x 200 DIP, origin 0, 0) and delivers one
// pointer action at a point in DIPs as the host's own input path does; `Settle` lays out and paints what is pending.
#include "DxUi/DxUi.h"
#include "DxUi/Embedded.h"

#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <utility>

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
    void OnHoverChanged(DxUi::ControlHost& host, bool isHovered) override
    {
        hovered = isHovered;
        Control::OnHoverChanged(host, isHovered);
    }
    void OnCaptureLost(DxUi::ControlHost& host) override
    {
        ++losses;
        Control::OnCaptureLost(host);
    }
    size_t downs  = 0u;
    size_t moves  = 0u;
    size_t ups    = 0u;
    size_t wheels = 0u;
    size_t losses = 0u;
    bool hovered  = false;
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

// Part D: a ScrollPanel returns itself from HitTest and forwards the pointer to its children. The scenes below sit in a
// ScrollPanel filling 320 x 200 DIP of the root, its content 1000 DIP high and scrolled by 50: a child laid out at content y is
// drawn at y - 50 before its effects. Transforms apply about the control's centre. The port also gives `Tap` (one touch contact
// down and up) and `DoubleClick` (the second click of a double click, right after a `Click` at the same point).
inline constexpr float kScrolledBy = 50.0f;

template <typename Port> DxUi::ScrollPanel& ScrolledPanel(Port& port)
{
    auto* scroll = port.Root().template AddChild<DxUi::ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
    scroll->SetContentHeight(1000.0f);
    scroll->SetScrollOffset(kScrolledBy);
    return *scroll;
}

[[nodiscard]] inline std::string Describe(D2D1_POINT_2F point)
{
    return "(" + std::to_string(point.x) + ", " + std::to_string(point.y) + ")";
}

// D1: a Button translated by (100, 0) in the scrolled panel (laid out 20 - 100 x 100 - 130, drawn 120 - 200 x 50 - 80) is
// clicked where it is drawn, and not where it was laid out (drawn 20 - 100 x 50 - 80 without the translation).
template <typename Port> Outcome ScrolledTranslatedButtonClicks(Port& port)
{
    DxUi::ScrollPanel& scroll = ScrolledPanel(port);
    auto* button              = scroll.AddChild<DxUi::Button>(L"Moved");
    button->SetBounds(D2D1::RectF(20.0f, 100.0f, 100.0f, 130.0f));
    size_t clicks = 0u;
    button->SetOnClick([&clicks] { ++clicks; });
    button->SetRenderTransform(D2D1::Matrix3x2F::Translation(100.0f, 0.0f));
    port.Settle();
    const float offset = scroll.GetScrollOffset();
    Click(port, 160.0f, 65.0f);
    const size_t drawnClicks = clicks;
    Click(port, 60.0f, 65.0f);
    port.Root().ClearChildren();
    return {offset == kScrolledBy && drawnClicks == 1u && clicks == 1u,
            "offset " + std::to_string(offset) + ", clicks where drawn " + std::to_string(drawnClicks) + ", where laid out " +
                std::to_string(clicks - drawnClicks)};
}

// D2: a Slider scaled 2 in the scrolled panel, pressed on its thumb where it is drawn and dragged: while captured (move, release)
// its value follows the drawn position. Own x 170 (three quarters of its track) is drawn at 200; its end, own 200, at 260.
template <typename Port> Outcome ScrolledScaledSliderFollows(Port& port)
{
    DxUi::ScrollPanel& scroll = ScrolledPanel(port);
    auto* slider              = scroll.AddChild<DxUi::Slider>();
    slider->SetBounds(D2D1::RectF(80.0f, 120.0f, 200.0f, 150.0f)); // centre (140, 135)
    slider->SetMinimum(0.0);
    slider->SetMaximum(100.0);
    slider->SetValue(0.0);
    slider->SetRenderTransform(D2D1::Matrix3x2F::Scale(2.0f, 2.0f));
    port.Settle();
    const auto drawn          = [](float x, float y) { return D2D1::Point2F((x - 140.0f) * 2.0f + 140.0f, (y - 135.0f) * 2.0f + 135.0f - kScrolledBy); };
    const D2D1_RECT_F thumb   = slider->DebugGetThumbRect();
    const D2D1_POINT_2F press = drawn((thumb.left + thumb.right) * 0.5f, (thumb.top + thumb.bottom) * 0.5f);
    const D2D1_POINT_2F three = drawn(170.0f, 135.0f);
    const D2D1_POINT_2F end   = drawn(200.0f, 135.0f);
    port.Pointer(DxUi::PointerAction::Move, press.x, press.y);
    port.Pointer(DxUi::PointerAction::Down, press.x, press.y);
    port.Pointer(DxUi::PointerAction::Move, three.x, three.y);
    const double atThree = slider->GetValue();
    port.Pointer(DxUi::PointerAction::Move, end.x, end.y);
    port.Pointer(DxUi::PointerAction::Up, end.x, end.y);
    const double released = slider->GetValue();
    port.Root().ClearChildren();
    return {atThree > 60.0 && atThree < 90.0 && released > 97.0,
            "value at the drawn three quarters " + std::to_string(atThree) + ", released at the drawn end " + std::to_string(released)};
}

// D3: a TextField translated by (80, 0) in the scrolled panel takes the caret and the double-clicked word that an untransformed
// TextField laid out where the first is drawn takes under the same pointer.
template <typename Port> Outcome ScrolledTranslatedTextFieldEdits(Port& port)
{
    const auto edit = [&port](bool transformed)
    {
        DxUi::ScrollPanel& scroll = ScrolledPanel(port);
        auto* field               = scroll.AddChild<DxUi::TextField>(L"alpha beta gamma delta");
        field->SetBounds(transformed ? D2D1::RectF(20.0f, 160.0f, 200.0f, 190.0f) : D2D1::RectF(100.0f, 160.0f, 280.0f, 190.0f));
        if (transformed)
            field->SetRenderTransform(D2D1::Matrix3x2F::Translation(80.0f, 0.0f));
        port.Settle();
        Click(port, 150.0f, 125.0f);
        const size_t caret = field->GetCaretIndex();
        port.DoubleClick(150.0f, 125.0f);
        const auto word = field->GetSelectionRange();
        port.Root().ClearChildren();
        return std::make_pair(caret, word ? *word : std::pair<size_t, size_t>{0u, 0u});
    };
    const auto reference = edit(false);
    const auto moved     = edit(true);
    const bool passed    = reference.first > 0u && reference.first < 22u && reference.second.second > reference.second.first && moved == reference;
    return {passed,
            "caret " + std::to_string(moved.first) + " (reference " + std::to_string(reference.first) + "), word " + std::to_string(moved.second.first) +
                " - " + std::to_string(moved.second.second) + " (reference " + std::to_string(reference.second.first) + " - " +
                std::to_string(reference.second.second) + ")"};
}

// D4: a probe rotated by 90 degrees in the scrolled panel (laid out 100 - 140 x 200 - 240, centre (120, 220)): own (130, 210) is
// drawn at content (130, 230), the panel's (130, 180). A press and its release there reach it at its own point.
template <typename Port> Outcome ScrolledRotatedProbeGetsItsOwnPoint(Port& port)
{
    DxUi::ScrollPanel& scroll = ScrolledPanel(port);
    auto* probe               = scroll.AddChild<PositionProbe>();
    probe->SetBounds(D2D1::RectF(100.0f, 200.0f, 140.0f, 240.0f));
    probe->SetRenderTransform(D2D1::Matrix3x2F::Rotation(90.0f));
    port.Settle();
    port.Pointer(DxUi::PointerAction::Move, 130.0f, 180.0f);
    port.Pointer(DxUi::PointerAction::Down, 130.0f, 180.0f);
    const D2D1_POINT_2F pressed = probe->last;
    port.Pointer(DxUi::PointerAction::Up, 130.0f, 180.0f);
    const D2D1_POINT_2F released = probe->last;
    const bool passed =
        probe->downs == 1u && probe->ups == 1u && Near(pressed.x, 130.0f) && Near(pressed.y, 210.0f) && Near(released.x, 130.0f) && Near(released.y, 210.0f);
    port.Root().ClearChildren();
    return {passed, "press " + Describe(pressed) + ", release " + Describe(released) + ", expected (130, 210)"};
}

// D5: an inner ScrollPanel translated by (120, 0) in the scrolled panel (laid out 20 - 160 x 140 - 240, drawn 140 - 280 x 90 - 190)
// with a probe at its own 30 - 80 x 150 - 190 (drawn 150 - 200 x 100 - 140): the wheel over the drawn probe reaches the probe
// at its own point, and the wheel over the drawn inner panel, away from the probe, scrolls the inner panel and not the outer.
template <typename Port> Outcome ScrolledInnerPanelTakesTheWheel(Port& port)
{
    DxUi::ScrollPanel& scroll = ScrolledPanel(port);
    auto* inner               = scroll.AddChild<DxUi::ScrollPanel>();
    inner->SetBounds(D2D1::RectF(20.0f, 140.0f, 160.0f, 240.0f));
    inner->SetContentHeight(400.0f);
    auto* probe = inner->AddChild<PositionProbe>();
    probe->SetBounds(D2D1::RectF(30.0f, 150.0f, 80.0f, 190.0f));
    inner->SetRenderTransform(D2D1::Matrix3x2F::Translation(120.0f, 0.0f));
    port.Settle();
    port.Pointer(DxUi::PointerAction::Move, 170.0f, 120.0f);
    port.Pointer(DxUi::PointerAction::Wheel, 170.0f, 120.0f); // own (50, 170)
    const D2D1_POINT_2F wheeled = probe->last;
    const size_t probeWheels    = probe->wheels;
    port.Pointer(DxUi::PointerAction::Move, 250.0f, 170.0f);
    port.Pointer(DxUi::PointerAction::Wheel, 250.0f, 170.0f);
    port.Settle();
    const float innerOffset = inner->GetScrollOffset();
    const float outerOffset = scroll.GetScrollOffset();
    const bool passed       = probeWheels == 1u && probe->wheels == 1u && Near(wheeled.x, 50.0f) && Near(wheeled.y, 170.0f) && outerOffset == kScrolledBy;
    port.Root().ClearChildren();
    return {passed,
            "probe wheels " + std::to_string(probeWheels) + " at " + Describe(wheeled) + " (expected (50, 170)), inner offset " + std::to_string(innerOffset) +
                ", outer offset " + std::to_string(outerOffset)};
}

// D6: the transform is on an ancestor between the ScrollPanel and the control: a panel translated by (60, 0) holds a probe laid
// out 20 - 80 x 120 - 160 (drawn 80 - 140 x 70 - 110). A click at (100, 90) reaches it at its own (40, 140).
template <typename Port> Outcome ScrolledProbeUnderATransformedPanel(Port& port)
{
    DxUi::ScrollPanel& scroll = ScrolledPanel(port);
    auto* panel               = scroll.AddChild<DxUi::Panel>();
    panel->SetBounds(D2D1::RectF(0.0f, 100.0f, 320.0f, 200.0f));
    auto* probe = panel->AddChild<PositionProbe>();
    probe->SetBounds(D2D1::RectF(20.0f, 120.0f, 80.0f, 160.0f));
    panel->SetRenderTransform(D2D1::Matrix3x2F::Translation(60.0f, 0.0f));
    port.Settle();
    port.Pointer(DxUi::PointerAction::Move, 100.0f, 90.0f);
    port.Pointer(DxUi::PointerAction::Down, 100.0f, 90.0f);
    const D2D1_POINT_2F pressed = probe->last;
    port.Pointer(DxUi::PointerAction::Up, 100.0f, 90.0f);
    const D2D1_POINT_2F released = probe->last; // read before the tree is cleared: that destroys the probe
    const bool passed            = probe->downs == 1u && Near(pressed.x, 40.0f) && Near(pressed.y, 140.0f) && Near(released.x, 40.0f);
    port.Root().ClearChildren();
    return {passed, "press " + Describe(pressed) + ", release " + Describe(released) + ", expected (40, 140)"};
}

// D7: a touch tap on the Button of D1 where it is drawn activates it.
template <typename Port> Outcome ScrolledTranslatedButtonTaps(Port& port)
{
    DxUi::ScrollPanel& scroll = ScrolledPanel(port);
    auto* button              = scroll.AddChild<DxUi::Button>(L"Tapped");
    button->SetBounds(D2D1::RectF(20.0f, 100.0f, 100.0f, 130.0f));
    size_t clicks = 0u;
    button->SetOnClick([&clicks] { ++clicks; });
    button->SetRenderTransform(D2D1::Matrix3x2F::Translation(100.0f, 0.0f));
    port.Settle();
    port.Tap(160.0f, 65.0f);
    port.Root().ClearChildren();
    return {clicks == 1u, "taps " + std::to_string(clicks)};
}

// D8: hover. A probe translated by (100, 0) in the scrolled panel (laid out 20 - 80 x 100 - 140, drawn 120 - 180 x 50 - 90) is
// hovered by the pointer at (150, 70) and reads its own (50, 120).
template <typename Port> Outcome ScrolledProbeHovered(Port& port)
{
    DxUi::ScrollPanel& scroll = ScrolledPanel(port);
    auto* probe               = scroll.AddChild<PositionProbe>();
    probe->SetBounds(D2D1::RectF(20.0f, 100.0f, 80.0f, 140.0f));
    probe->SetRenderTransform(D2D1::Matrix3x2F::Translation(100.0f, 0.0f));
    port.Settle();
    port.Pointer(DxUi::PointerAction::Move, 150.0f, 70.0f);
    const bool hovered     = probe->hovered;
    const D2D1_POINT_2F at = probe->last;
    port.Pointer(DxUi::PointerAction::Leave, -10.0f, -10.0f);
    const auto moves = probe->moves; // read before the tree is cleared: that destroys the probe
    port.Root().ClearChildren();
    return {hovered && moves >= 1u && Near(at.x, 50.0f) && Near(at.y, 120.0f),
            std::string(hovered ? "hovered" : "NOT hovered") + " at " + Describe(at) + ", expected (50, 120)"};
}

// D9: the probe of D8, pressed (the panel forwards the gesture to it), then scaled to 0: its moves are not delivered and the
// release that ends the gesture reaches it as a capture loss (it has no position in the probe's coordinates).
template <typename Port> Outcome ScrolledSingularProbeLosesTheCapture(Port& port)
{
    DxUi::ScrollPanel& scroll = ScrolledPanel(port);
    auto* probe               = scroll.AddChild<PositionProbe>();
    probe->SetBounds(D2D1::RectF(20.0f, 100.0f, 80.0f, 140.0f));
    probe->SetRenderTransform(D2D1::Matrix3x2F::Translation(100.0f, 0.0f));
    port.Settle();
    port.Pointer(DxUi::PointerAction::Move, 150.0f, 70.0f);
    port.Pointer(DxUi::PointerAction::Down, 150.0f, 70.0f);
    probe->SetRenderTransform(D2D1::Matrix3x2F::Scale(0.0f, 0.0f));
    const size_t movesBefore = probe->moves;
    port.Pointer(DxUi::PointerAction::Move, 160.0f, 70.0f);
    port.Pointer(DxUi::PointerAction::Up, 160.0f, 70.0f);
    const bool passed        = probe->downs == 1u && probe->moves == movesBefore && probe->ups == 0u && probe->losses == 1u && std::isfinite(probe->last.x);
    const std::string detail = "moves after " + std::to_string(probe->moves - movesBefore) + ", releases " + std::to_string(probe->ups) + ", capture losses " +
                               std::to_string(probe->losses);
    port.Root().ClearChildren();
    return {passed, detail};
}

// D10: a container hands the press to its children to ask whether it dismisses an open overlay
// (Control::DismissOverlayOnPointerDown, which the native host runs before each press). A ComboBox translated by (140, 0)
// (laid out 20 - 160 x 20 - 52, drawn 160 - 300) opened by a click where it is drawn keeps its popup open for a click on its
// third item where that is drawn, and selects it.
template <typename Port> Outcome TranslatedComboBoxPopupClicks(Port& port)
{
    auto* combo = port.Root().template AddChild<DxUi::ComboBox>();
    combo->SetBounds(D2D1::RectF(20.0f, 20.0f, 160.0f, 52.0f));
    combo->SetItems({{L"a", L"Alpha"}, {L"b", L"Beta"}, {L"c", L"Gamma"}});
    combo->SetRenderTransform(D2D1::Matrix3x2F::Translation(140.0f, 0.0f));
    port.Settle();
    Click(port, 230.0f, 36.0f);
    port.Settle();
    const bool opened      = combo->DebugIsPopupOpen();
    const D2D1_RECT_F item = combo->DebugGetPopupItemRect(2u, &port.Host());
    const float x          = (item.left + item.right) * 0.5f + 140.0f;
    const float y          = (item.top + item.bottom) * 0.5f;
    Click(port, x, y);
    const std::optional<size_t> selected = combo->GetSelectedIndex();
    port.Root().ClearChildren();
    return {opened && selected && *selected == 2u,
            std::string(opened ? "opened" : "NOT opened") + ", click at " + Describe(D2D1::Point2F(x, y)) + " selected " +
                (selected ? std::to_string(*selected) : std::string("none"))};
}

// Part E (1): hover follows a moving effect. The port's `Advance` runs one animation tick (16 ms) and returns the hover updates
// that tick ran for a moved effect (the work counter effectHoverUpdates). The mouse rests at (240, 35) over empty space; a Button
// laid out 20 - 100 x 20 - 50 slides by (180, 0) under it and is hovered with no pointer message, slides back and is not; ticks
// that move only its opacity run no hover update; with the mouse button held (pressed on empty space) a slide changes nothing;
// after a touch tap there (no mouse at rest) a slide changes nothing either.
template <typename Port> Outcome HoverFollowsAMovingEffect(Port& port)
{
    auto* button = port.Root().template AddChild<DxUi::Button>(L"Slides");
    button->SetBounds(D2D1::RectF(20.0f, 20.0f, 100.0f, 50.0f));
    port.Settle();
    const auto slide = [&](float x)
    {
        button->SetRenderTransform(D2D1::Matrix3x2F::Translation(x, 0.0f), DxUi::PropertyMotion::SpringSpatial);
        size_t updates = 0u;
        for (int frame = 0; frame < 120; ++frame)
            updates += port.Advance();
        return updates;
    };
    port.Pointer(DxUi::PointerAction::Move, 240.0f, 35.0f);
    const bool before       = button->IsHovered();
    const size_t inUpdates  = slide(180.0f);
    const bool slidIn       = button->IsHovered();
    const size_t outUpdates = slide(0.0f);
    const bool slidOut      = button->IsHovered();
    // Only the opacity moves: ticks run, no hover update.
    button->SetOpacity(0.5f, DxUi::PropertyMotion::CurveFade);
    size_t fadeUpdates = 0u;
    for (int frame = 0; frame < 30; ++frame)
        fadeUpdates += port.Advance();
    // Held: pressed on empty space, nothing captures; a slide under the held mouse is not hovered.
    port.Pointer(DxUi::PointerAction::Down, 240.0f, 35.0f);
    const size_t heldUpdates = slide(180.0f);
    const bool heldHovered   = button->IsHovered();
    port.Pointer(DxUi::PointerAction::Up, 240.0f, 35.0f);
    // A real move there hovers it: the slide did put it under the pointer.
    port.Pointer(DxUi::PointerAction::Move, 240.0f, 35.0f);
    const bool movedOnto = button->IsHovered();
    // A touch tap leaves no mouse at rest: the Button slides away, a finger taps where the mouse rests, and a slide back under
    // that point hovers nothing.
    static_cast<void>(slide(0.0f));
    port.Tap(240.0f, 35.0f);
    const size_t touchUpdates = slide(180.0f);
    const bool touchHovered   = button->IsHovered();
    port.Root().ClearChildren();
    port.Pointer(DxUi::PointerAction::Leave, -10.0f, -10.0f);
    const bool passed = ! before && slidIn && inUpdates >= 1u && ! slidOut && outUpdates >= 1u && fadeUpdates == 0u && heldUpdates == 0u && ! heldHovered &&
                        movedOnto && touchUpdates == 0u && ! touchHovered;
    return {passed,
            std::string("slid in ") + (slidIn ? "hovered" : "NOT hovered") + " (" + std::to_string(inUpdates) + " updates), slid out " +
                (slidOut ? "STILL hovered" : "not hovered") + " (" + std::to_string(outUpdates) + "), opacity-only updates " + std::to_string(fadeUpdates) +
                ", held " + (heldHovered ? "HOVERED" : "not hovered") + " (" + std::to_string(heldUpdates) + "), after a move " +
                (movedOnto ? "hovered" : "NOT hovered") + ", after a tap " + (touchHovered ? "HOVERED" : "not hovered") + " (" + std::to_string(touchUpdates) +
                ")"};
}
} // namespace RenderEffectsInputTest
