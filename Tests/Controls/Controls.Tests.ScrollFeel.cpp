// Scrolling feel at the control level (plan W5.7; Specs/UI/UI_InputAndAccessibility.md, "Scrolling feel"): a ScrollPanel's
// touch and pen pan through the host's real WM_POINTER* path, the children that keep their own drag, the contact's sample
// time, a fling whose scroller leaves the tree, the edge-fade token and the notch accumulation shared by Menu and ComboBox.
// Every pointer message is handed to a host without a window; the pointer seam's test reader stands in for GetPointerInfo.
// Nothing here injects input, takes focus or moves the pointer. Run in the Animation suite.
#include "Controls.Tests.ScrollMotion.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls/DxUi.ScrollMotion.h"
#include "Support.Tests.PointerContacts.h"

#include <DxUi/ThemeColors.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <memory>
#include <optional>
#include <string>

// Scenes are owned in place and never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4623 4625 4626 5026 5027)
namespace
{
using PointerContactsTest::ContactLog;
using PointerContactsTest::ContactProbe;
using PointerContactsTest::FakePointers;
using namespace PointerContactsTest; // the flag constants

// A host without a window (a client point is a screen point, 96 DPI): a 300 x 200 ScrollPanel over 1000 DIP of content
// holding a probe at the content's top left and a vertical slider beside it.
class PanScene final
{
public:
    explicit PanScene(bool reducedMotion = true)
    {
        auto theme          = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion = reducedMotion;
        host.SetTheme(theme);
        auto root = std::make_unique<DxUi::Panel>();
        scroll    = root->AddChild<DxUi::ScrollPanel>();
        scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
        scroll->SetContentHeight(1'000.0f);
        probe = scroll->AddChild<ContactProbe>(log);
        probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 100.0f));
        slider = scroll->AddChild<DxUi::Slider>();
        slider->SetOrientation(DxUi::SliderOrientation::Vertical);
        slider->SetMinimum(0.0);
        slider->SetMaximum(100.0);
        slider->SetValue(50.0);
        slider->SetBounds(D2D1::RectF(220.0f, 0.0f, 260.0f, 180.0f));
        host.SetRoot(std::move(root));
        host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));
    }
    bool Send(UINT message, UINT32 id)
    {
        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, message, MAKEWPARAM(static_cast<WORD>(id), 0u), 0, handled));
        return handled;
    }
    bool SendMouse(UINT message, WPARAM wParam, int x, int y)
    {
        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, message, wParam, MAKELPARAM(x, y), handled));
        return handled;
    }
    // One touch contact: down at `from`, then a move to each point of `path`, `stepMs` apart on the contact's clock.
    void TouchDrag(FakePointers& fake, UINT32 id, POINT from, std::initializer_list<POINT> path, DWORD startMs, DWORD stepMs = 8u)
    {
        fake.SetTimeMs(startMs);
        fake.Touch(id, from, kTouchDown);
        static_cast<void>(Send(WM_POINTERDOWN, id));
        DWORD at = startMs;
        for (const POINT& point : path)
        {
            at += stepMs;
            fake.SetTimeMs(at);
            fake.Touch(id, point, kTouchMove);
            static_cast<void>(Send(WM_POINTERUPDATE, id));
        }
        lastPoint = path.size() == 0u ? from : *(path.end() - 1);
        lastMs    = at;
    }
    void TouchLift(FakePointers& fake, UINT32 id)
    {
        fake.SetTimeMs(lastMs);
        fake.Touch(id, lastPoint, kTouchUp);
        static_cast<void>(Send(WM_POINTERUP, id));
    }

    DxUi::WindowHost host;
    ContactLog log;
    DxUi::ScrollPanel* scroll = nullptr;
    ContactProbe* probe       = nullptr;
    DxUi::Slider* slider      = nullptr;
    POINT lastPoint{};
    DWORD lastMs = 0u;
};
} // namespace

// A touch press on a child is the child's until the contact travels past 8 DIP along the axis the panel scrolls. Then the
// panel takes the gesture: the child hears that its capture was lost (and never sees a release, so no click), and the
// content follows the contact exactly from there. Under reduced motion the content rests where the contact lifts.
void TestScrollFeelPanelPanCancelsTheChildPress()
{
    PanScene scene;
    FakePointers fake;
    scene.TouchDrag(fake, 7u, POINT{50, 80}, {POINT{50, 75}}, 1'000u);
    Require(scene.log.down == 1u && scene.log.move == 1u && scene.scroll->GetScrollOffset() == 0.0f,
            "a contact within the slop is the child's press and move; the panel does not scroll");
    Require(! DxUi::HeldPressAccess::PressIsHeldGesture(scene.scroll), "a finger within the slop is no held gesture: it may still long-press");
    fake.SetTimeMs(1'016u);
    fake.Touch(7u, POINT{50, 60}, kTouchMove);
    static_cast<void>(scene.Send(WM_POINTERUPDATE, 7u));
    Require(scene.log.captureLost == 1u, "past the slop the panel takes the gesture and the child hears its capture lost");
    Require(DxUi::HeldPressAccess::PressIsHeldGesture(scene.scroll), "the panel's started pan is a held gesture: its lift never long-presses");
    Require(scene.scroll->GetScrollOffset() == 0.0f, "the takeover itself moves nothing");
    fake.SetTimeMs(1'024u);
    fake.Touch(7u, POINT{50, 20}, kTouchMove);
    static_cast<void>(scene.Send(WM_POINTERUPDATE, 7u));
    Require(scene.scroll->GetScrollOffset() == 40.0f, "and the content follows the contact exactly: 40 DIP up, 40 DIP scrolled");
    const size_t movesBefore = scene.log.move;
    scene.lastPoint          = POINT{50, 20};
    scene.lastMs             = 1'030u;
    scene.TouchLift(fake, 7u);
    Require(scene.log.up == 0u && scene.log.move == movesBefore, "the child sees neither the pan's moves nor its release");
    Require(scene.scroll->GetScrollOffset() == 40.0f, "under reduced motion the content rests where the contact lifted");
    Require(scene.host.GetCapturedControl() == nullptr, "and the lift releases the capture");
    Require(! DxUi::HeldPressAccess::PressIsHeldGesture(scene.scroll), "and no gesture is held after it");
}

// A vertical slider keeps a vertical drag: the panel never takes it, whatever the distance.
void TestScrollFeelVerticalSliderKeepsItsDrag()
{
    PanScene scene;
    FakePointers fake;
    const double before = scene.slider->GetValue();
    scene.TouchDrag(fake, 3u, POINT{240, 90}, {POINT{240, 80}, POINT{240, 60}, POINT{240, 40}}, 2'000u);
    Require(scene.scroll->GetScrollOffset() == 0.0f, "a vertical drag on a vertical slider does not pan its scroll panel");
    Require(scene.slider->GetValue() != before, "the slider follows its own drag");
    scene.TouchLift(fake, 3u);
}

// A pen pans as touch does; a pen with its barrel button pressed never pans; the mouse never pans.
void TestScrollFeelPenPansAndNeitherABarrelPenNorTheMouseDoes()
{
    PanScene scene;
    FakePointers fake;
    fake.Pen(5u, POINT{100, 150}, kPenDown, 512u);
    static_cast<void>(scene.Send(WM_POINTERDOWN, 5u));
    fake.Pen(5u, POINT{100, 130}, kPenMove, 512u);
    static_cast<void>(scene.Send(WM_POINTERUPDATE, 5u));
    fake.Pen(5u, POINT{100, 100}, kPenMove, 512u);
    static_cast<void>(scene.Send(WM_POINTERUPDATE, 5u));
    Require(scene.scroll->GetScrollOffset() == 30.0f, "a pen drag on the panel's empty content pans it");
    fake.Pen(5u, POINT{100, 100}, kPenUp);
    static_cast<void>(scene.Send(WM_POINTERUP, 5u));

    fake.Pen(6u, POINT{100, 150}, kPenDown, 512u, 0, 0, PEN_FLAG_BARREL);
    static_cast<void>(scene.Send(WM_POINTERDOWN, 6u));
    fake.Pen(6u, POINT{100, 100}, kPenMove, 512u, 0, 0, PEN_FLAG_BARREL);
    static_cast<void>(scene.Send(WM_POINTERUPDATE, 6u));
    Require(scene.scroll->GetScrollOffset() == 30.0f, "a barrel pen never pans");
    fake.Pen(6u, POINT{100, 100}, kPenUp, 0u, 0, 0, PEN_FLAG_BARREL);
    static_cast<void>(scene.Send(WM_POINTERUP, 6u));

    static_cast<void>(scene.SendMouse(WM_MOUSEMOVE, 0u, 100, 150));
    static_cast<void>(scene.SendMouse(WM_LBUTTONDOWN, MK_LBUTTON, 100, 150));
    static_cast<void>(scene.SendMouse(WM_MOUSEMOVE, MK_LBUTTON, 100, 120));
    static_cast<void>(scene.SendMouse(WM_MOUSEMOVE, MK_LBUTTON, 100, 60));
    static_cast<void>(scene.SendMouse(WM_LBUTTONUP, 0u, 100, 60));
    Require(scene.scroll->GetScrollOffset() == 30.0f, "the mouse never pans");
}

// A native host gives each contact event the sample's own time (POINTER_INFO's dwTime here, as the fake reports no
// performance count), and stamps an event that has none with its own clock when it dispatches it.
void TestScrollFeelHostStampsTheContactTime()
{
    PanScene scene;
    FakePointers fake;
    fake.SetTimeMs(4'321u);
    fake.Touch(9u, POINT{100, 150}, kTouchDown);
    static_cast<void>(scene.Send(WM_POINTERDOWN, 9u));
    Require(scene.host.GetPointerDetails().timeUs == 4'321'000u, "the contact's event carries its sample time in microseconds");
    fake.SetTimeMs(0u);
    fake.Touch(9u, POINT{100, 150}, kTouchUp);
    static_cast<void>(scene.Send(WM_POINTERUP, 9u));

    DxUi::PointerDetails unstamped;
    unstamped.device      = DxUi::PointerDevice::Touch;
    unstamped.id          = 11u;
    const uint64_t before = DxUi::Detail::PointerClockNowUs();
    scene.host.DebugSetPointerDetails(unstamped);
    const uint64_t after = DxUi::Detail::PointerClockNowUs();
    const uint64_t time  = scene.host.GetPointerDetails().timeUs;
    Require(time >= before && time <= after, "an event without a sample time is stamped with the host's clock at dispatch");
}

// With motion on, a touch released at speed flings the panel; the panel then leaves the tree, or is hidden, while the
// fling runs. The host's next frames touch nothing that left (run under ASan in the lifetime suites) and a hidden fling
// asks for no frame.
void TestScrollFeelFlingSurvivesTheScrollerLeaving()
{
    for (const bool remove : {false, true})
    {
        PanScene scene(false);
        FakePointers fake;
        uint64_t tickMs = 50'000u;
        scene.host.DebugSetAnimationClockForTest(tickMs);
        const auto restoreClock = wil::scope_exit([&] { scene.host.DebugSetAnimationClockForTest(std::nullopt); });
        scene.TouchDrag(
            fake,
            12u,
            POINT{100, 190},
            {POINT{100, 182}, POINT{100, 174}, POINT{100, 166}, POINT{100, 158}, POINT{100, 150}, POINT{100, 142}, POINT{100, 134}, POINT{100, 126}},
            10'000u);
        scene.TouchLift(fake, 12u);
        const float atLift = scene.scroll->GetScrollOffset();
        tickMs += 50u;
        scene.host.DebugSetAnimationClockForTest(tickMs);
        static_cast<void>(scene.host.DebugAnimationTickForTest(tickMs));
        Require(scene.scroll->GetScrollOffset() > atLift,
                std::format("a 1000 DIP/s lift flings the panel ({:.3f} after 50 ms from {:.3f})", scene.scroll->GetScrollOffset(), atLift).c_str());
        if (remove)
        {
            auto& root                           = *static_cast<DxUi::Panel*>(scene.host.GetRoot());
            std::unique_ptr<DxUi::Control> taken = root.TakeChild(0u);
            Require(taken.get() == scene.scroll, "the flinging panel leaves the tree");
            taken.reset();
            scene.scroll = nullptr;
        }
        else
        {
            scene.scroll->SetVisible(false);
            // W5.7 review (d): right after hiding, not once the fling would have settled. The first frame finds the panel
            // hidden and asks for no further frame, although the fling has about a second left to run.
            tickMs += 16u;
            scene.host.DebugSetAnimationClockForTest(tickMs);
            const bool asked = scene.host.DebugAnimationTickForTest(tickMs);
            Require(! asked && scene.host.DebugGetFrameScheduleWakeForTest().kind == 0u,
                    "a hidden fling asks for no frame from the first frame after the hiding");
        }
        for (int frame = 0; frame < 10; ++frame)
        {
            tickMs += 16u;
            scene.host.DebugSetAnimationClockForTest(tickMs);
            static_cast<void>(scene.host.DebugAnimationTickForTest(tickMs));
        }
        tickMs += 10'000u;
        scene.host.DebugSetAnimationClockForTest(tickMs);
        static_cast<void>(scene.host.DebugAnimationTickForTest(tickMs));
        Require(! scene.host.DebugAnimationTickForTest(tickMs + 16u), "once the fling is gone or settled the host asks for no frame");
    }
}

// The edge fade is a theme token: 16 DIP by default, in both bases; none in High Contrast.
void TestScrollFeelEdgeFadeIsAThemeToken()
{
    Require(DxUi::MakeDefaultThemePalette(false).scrollEdgeFadeDip == 16.0f && DxUi::MakeDefaultThemePalette(true).scrollEdgeFadeDip == 16.0f,
            "the default edge fade is 16 DIP in the light and dark themes");
    DxUi::ThemeColors colors{.sizeBytes = sizeof(DxUi::ThemeColors)};
    colors.backgroundArgb = 0xFF000000u;
    colors.textArgb       = 0xFFFFFFFFu;
    colors.accentArgb     = 0xFF1AEBFFu;
    colors.darkMode       = TRUE;
    colors.darkBase       = TRUE;
    colors.highContrast   = FALSE;
    Require(DxUi::MakeThemePalette(colors).scrollEdgeFadeDip == 16.0f, "a viewer theme keeps the fade");
    colors.highContrast = TRUE;
    Require(DxUi::MakeThemePalette(colors).scrollEdgeFadeDip == 0.0f, "High Contrast draws no fade");
}

// W5.7 review H1: a child whose press gives the contact away (here its handler captures the pointer and sees the contact
// lift, as a nested loop that eats the lift does) leaves the panel without a capture and without a pending pan, so a later drag still pans.
void TestScrollFeelPanelTakesNoCaptureAfterThePressLetGo()
{
    PanScene scene;
    FakePointers fake;
    fake.SetTimeMs(1'000u);
    scene.log.onDown = [&](DxUi::ControlHost& host)
    {
        // The child holds the pointer itself while its nested loop runs, so the lift reaches it and not the panel.
        host.CaptureMouse(scene.probe);
        fake.Touch(4u, POINT{50, 80}, kTouchUp);
        static_cast<void>(scene.Send(WM_POINTERUP, 4u));
    };
    fake.Touch(4u, POINT{50, 80}, kTouchDown);
    static_cast<void>(scene.Send(WM_POINTERDOWN, 4u));
    scene.log.onDown = nullptr;
    Require(scene.log.down == 1u, "the child takes the press");
    Require(scene.host.GetCapturedControl() == nullptr, "W5.7 review H1: the panel takes no capture once its child's press let the contact go");
    Require(! DxUi::HeldPressAccess::PressIsHeldGesture(scene.scroll), "and holds no gesture");
    scene.TouchDrag(fake, 5u, POINT{100, 150}, {POINT{100, 140}, POINT{100, 100}}, 2'000u);
    Require(scene.scroll->GetScrollOffset() == 40.0f, "W5.7 review H1: no pan is left pending, so a later drag pans");
    scene.TouchLift(fake, 5u);
}

// W5.7 review M3 and M2: a tap that stops a fling reaches no child (neither its press nor its release), and the content
// stays where the tap caught it.
void TestScrollFeelTapThatStopsAFlingReachesNoChild()
{
    PanScene scene(false);
    scene.probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 600.0f));
    FakePointers fake;
    uint64_t tickMs = 50'000u;
    scene.host.DebugSetAnimationClockForTest(tickMs);
    const auto restoreClock = wil::scope_exit([&] { scene.host.DebugSetAnimationClockForTest(std::nullopt); });
    scene.TouchDrag(fake,
                    12u,
                    POINT{100, 190},
                    {POINT{100, 182}, POINT{100, 174}, POINT{100, 166}, POINT{100, 158}, POINT{100, 150}, POINT{100, 142}, POINT{100, 134}, POINT{100, 126}},
                    10'000u);
    scene.TouchLift(fake, 12u);
    tickMs += 50u;
    scene.host.DebugSetAnimationClockForTest(tickMs);
    static_cast<void>(scene.host.DebugAnimationTickForTest(tickMs));
    const float caught   = scene.scroll->GetScrollOffset();
    const size_t downs   = scene.log.down;
    const size_t ups     = scene.log.up;
    const size_t doubles = scene.log.doubleClick;
    fake.SetTimeMs(20'000u);
    fake.Touch(13u, POINT{100, 100}, kTouchDown);
    static_cast<void>(scene.Send(WM_POINTERDOWN, 13u));
    Require(scene.log.down == downs && scene.log.doubleClick == doubles, "W5.7 review M3: the press that stops a fling reaches no child");
    Require(scene.scroll->GetScrollOffset() == caught, "the contact catches the fling where it is drawn");
    fake.SetTimeMs(20'050u);
    fake.Touch(13u, POINT{100, 100}, kTouchUp);
    static_cast<void>(scene.Send(WM_POINTERUP, 13u));
    Require(scene.log.up == ups, "and neither does its release");
    tickMs += 100u;
    scene.host.DebugSetAnimationClockForTest(tickMs);
    static_cast<void>(scene.host.DebugAnimationTickForTest(tickMs));
    Require(scene.scroll->GetScrollOffset() == caught && scene.host.GetCapturedControl() == nullptr, "the content rests where the tap caught it");
}

// W5.7 review M6: the controls that keep their own drag keep it in subclasses too: an application's ScrollPanel nested in a
// panel pans itself, and a pen on a TextField subclass selects text.
namespace
{
class ScrollPanelSubclass final : public DxUi::ScrollPanel
{
};
class TextFieldSubclass final : public DxUi::TextField
{
};
} // namespace

void TestScrollFeelSubclassesKeepTheirDrag()
{
    PanScene scene;
    auto* inner = scene.scroll->AddChild<ScrollPanelSubclass>();
    inner->SetBounds(D2D1::RectF(0.0f, 300.0f, 200.0f, 400.0f));
    inner->SetContentHeight(500.0f);
    Require(DxUi::Detail::ControlKeepsDragAlong(*inner, DxUi::Detail::ScrollPanAxis::Vertical, 10.0, DxUi::PointerDevice::Touch, true),
            "W5.7 review M6: a ScrollPanel subclass that can scroll keeps a vertical drag");
    auto* field = scene.scroll->AddChild<TextFieldSubclass>();
    Require(DxUi::Detail::ControlKeepsDragAlong(*field, DxUi::Detail::ScrollPanAxis::Vertical, 10.0, DxUi::PointerDevice::Pen, true),
            "W5.7 review M6: a pen keeps its drag on a TextField subclass (it selects text)");
}

// W5.7 re-review, point 14 (a), through the controls. A ScrollPanel that scrolls up and down never pans sideways: a horizontal
// touch drag on a field inside it stays with the field (its moves and release, no capture lost, the panel still), while a
// vertical one on the same field is the panel's pan (so the scene can take a drag at all). This holds for any child: it does
// not prove that a TextField subclass is recognised (TestScrollFeelTextFieldSubclassKeepsAVerticalPenDrag does).
namespace
{
class CountingTextField final : public DxUi::TextField
{
public:
    bool OnMouseMove(DxUi::ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override
    {
        ++moves;
        return DxUi::TextField::OnMouseMove(host, point, modifiers);
    }
    bool OnMouseUp(DxUi::ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override
    {
        ++ups;
        return DxUi::TextField::OnMouseUp(host, point, rightButton, modifiers);
    }
    void OnCaptureLost(DxUi::ControlHost& host) override
    {
        ++captureLost;
        DxUi::TextField::OnCaptureLost(host);
    }

    size_t moves       = 0u;
    size_t ups         = 0u;
    size_t captureLost = 0u;
};
} // namespace

void TestScrollFeelPanelLeavesAHorizontalTouchDragToAField()
{
    PanScene scene;
    auto* field = scene.scroll->AddChild<CountingTextField>();
    field->SetBounds(D2D1::RectF(10.0f, 120.0f, 210.0f, 150.0f));
    field->SetText(L"A line of text wider than the field it is typed in, so a drag along it has somewhere to go");
    FakePointers fake;
    scene.TouchDrag(fake, 9u, POINT{60, 135}, {POINT{75, 136}, POINT{95, 134}, POINT{120, 135}, POINT{150, 136}}, 1'000u);
    // (The panel holds the host's capture while a touch press may still become its pan, and forwards the press to the field.)
    Require(field->captureLost == 0u,
            std::format("point 14 (a): a horizontal touch drag on a TextField subclass stays with the field (capture lost {})", field->captureLost).c_str());
    Require(
        field->moves == 4u && scene.scroll->GetScrollOffset() == 0.0f,
        std::format("the field sees every move of it and the panel does not scroll (moves {}, offset {:.3f})", field->moves, scene.scroll->GetScrollOffset())
            .c_str());
    scene.TouchLift(fake, 9u);
    Require(field->ups == 1u && field->captureLost == 0u && scene.host.GetCapturedControl() == nullptr, "and the field sees its release");

    scene.TouchDrag(fake, 10u, POINT{60, 140}, {POINT{60, 130}, POINT{60, 110}, POINT{60, 90}}, 2'000u);
    Require(field->captureLost == 1u && scene.scroll->GetScrollOffset() > 0.0f,
            std::format("a vertical touch drag on the same field is the panel's pan (capture lost {}, offset {:.3f})",
                        field->captureLost,
                        scene.scroll->GetScrollOffset())
                .c_str());
    scene.TouchLift(fake, 10u);
    Require(field->ups == 1u, "and the field sees no release of it");
}

// W5.7 review of round four, L1: a vertical pen drag on a TextField SUBCLASS inside a ScrollPanel that scrolls up and down
// stays with the field (a pen selects text, as the mouse does): the subclass is recognised as a TextField, the panel takes
// no capture from it and does not scroll.
void TestScrollFeelTextFieldSubclassKeepsAVerticalPenDrag()
{
    PanScene scene;
    auto* field = scene.scroll->AddChild<CountingTextField>();
    field->SetBounds(D2D1::RectF(10.0f, 120.0f, 210.0f, 150.0f));
    field->SetText(L"A line of text wider than the field it is typed in, so a drag along it has somewhere to go");
    FakePointers fake;
    fake.SetTimeMs(1'000u);
    fake.Pen(12u, POINT{60, 140}, kPenDown);
    static_cast<void>(scene.Send(WM_POINTERDOWN, 12u));
    DWORD at = 1'000u;
    for (const LONG y : {130, 110, 90, 70})
    {
        at += 8u;
        fake.SetTimeMs(at);
        fake.Pen(12u, POINT{60, y}, kPenMove);
        static_cast<void>(scene.Send(WM_POINTERUPDATE, 12u));
    }
    Require(field->captureLost == 0u && scene.scroll->GetScrollOffset() == 0.0f,
            std::format("W5.7 review L1: a vertical pen drag on a TextField subclass stays with the field (capture lost {}, panel offset {:.3f})",
                        field->captureLost,
                        scene.scroll->GetScrollOffset())
                .c_str());
    Require(field->moves == 4u, std::format("the field sees every move of it (moves {})", field->moves).c_str());
    fake.Pen(12u, POINT{60, 70}, kPenUp);
    static_cast<void>(scene.Send(WM_POINTERUP, 12u));
    Require(field->ups == 1u && field->captureLost == 0u, "and the field sees its release");
}

// W5.7 review M7: what the application reads of a ScrollPanel stays inside its range while the rubber band shows an
// overscroll: GetScrollOffset and the scroll-changed callback.
void TestScrollFeelPanelReportsNoOverscroll()
{
    PanScene scene(false);
    FakePointers fake;
    float lowest = 0.0f;
    scene.scroll->SetOnScrollChanged([&](float offset) { lowest = (std::min)(lowest, offset); });
    scene.host.DebugSetAnimationClockForTest(50'000u);
    const auto restoreClock = wil::scope_exit([&] { scene.host.DebugSetAnimationClockForTest(std::nullopt); });
    scene.TouchDrag(fake, 14u, POINT{100, 110}, {POINT{100, 120}, POINT{100, 180}}, 10'000u);
    Require(
        scene.scroll->GetScrollOffset() == 0.0f && lowest == 0.0f,
        std::format("W5.7 review M7: a pan down at the top reports offset 0 (observed {:.3f}, lowest callback {:.3f})", scene.scroll->GetScrollOffset(), lowest)
            .c_str());
    Require(DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*scene.scroll) < 0.0f, "while the content is drawn past the top edge");
    scene.TouchLift(fake, 14u);
}

// W5.7 re-review L-f: a ScrollPanel drawn overscrolled at its top reports offset 0; a content height or a viewport that
// changes then clamps the drawn offset, but the reported offset was 0 and is 0, so the scroll-changed callback is not called.
void TestScrollFeelPanelReportsNoChangeThatChangedNothing()
{
    PanScene scene(false);
    FakePointers fake;
    size_t calls = 0u;
    scene.scroll->SetOnScrollChanged([&](float) { ++calls; });
    scene.host.DebugSetAnimationClockForTest(50'000u);
    const auto restoreClock = wil::scope_exit([&] { scene.host.DebugSetAnimationClockForTest(std::nullopt); });
    scene.TouchDrag(fake, 14u, POINT{100, 110}, {POINT{100, 120}, POINT{100, 180}}, 10'000u);
    Require(DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*scene.scroll) < -1.0f && calls == 0u,
            "the pan draws the content past the top and reports nothing");
    scene.scroll->SetContentHeight(1'200.0f);
    Require(scene.scroll->GetScrollOffset() == 0.0f && calls == 0u,
            std::format("W5.7 re-review L-f: a content height changed while overscrolled reports no scroll change (offset {:.3f}, {} calls)",
                        scene.scroll->GetScrollOffset(),
                        calls)
                .c_str());
    fake.SetTimeMs(10'500u);
    fake.Touch(14u, POINT{100, 195}, kTouchMove);
    static_cast<void>(scene.Send(WM_POINTERUPDATE, 14u));
    scene.lastPoint = POINT{100, 195};
    scene.lastMs    = 10'500u;
    Require(DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*scene.scroll) < -1.0f, "a second pull draws the content past the top again");
    scene.scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    Require(scene.scroll->GetScrollOffset() == 0.0f && calls == 0u,
            std::format("W5.7 re-review L-f: a viewport resized while overscrolled reports no scroll change (offset {:.3f}, {} calls)",
                        scene.scroll->GetScrollOffset(),
                        calls)
                .c_str());
    scene.TouchLift(fake, 14u);
}

// W5.7 on W5.3: an anchor of a control inside a ScrollPanel is where the control is drawn, overscroll included. While a pan
// pulls the content past the top, a Button's keyboard and pointer context-menu anchors move down with its picture, although
// the offset the panel reports stays 0.
void TestScrollFeelAnchorsFollowTheDrawnOffset()
{
    PanScene scene(false);
    FakePointers fake;
    auto* button = scene.scroll->AddChild<DxUi::Button>(L"Menu");
    button->SetBounds(D2D1::RectF(20.0f, 120.0f, 90.0f, 150.0f));
    POINT anchor{-1, -1};
    button->SetOnContextMenu([&anchor](POINT point, bool) { anchor = point; });
    scene.host.DebugSetAnimationClockForTest(50'000u);
    const auto restoreClock = wil::scope_exit([&] { scene.host.DebugSetAnimationClockForTest(std::nullopt); });
    scene.TouchDrag(fake, 14u, POINT{100, 110}, {POINT{100, 120}, POINT{100, 180}}, 10'000u);
    const float drawn = DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*scene.scroll);
    Require(scene.scroll->GetScrollOffset() == 0.0f && drawn < -1.0f,
            std::format("a pan down at the top draws the content past the top edge and reports offset 0 (reported {:.3f}, drawn {:.3f})",
                        scene.scroll->GetScrollOffset(),
                        drawn)
                .c_str());
    const bool keyboard        = button->OnContextMenu(scene.host, true, D2D1::Point2F());
    const POINT keyboardAnchor = anchor;
    const POINT keyboardWanted = scene.host.DipPointToScreenPoint(D2D1::Point2F(36.0f, 135.0f - drawn));
    const bool pointer         = button->OnContextMenu(scene.host, false, D2D1::Point2F(30.0f, 130.0f)); // the content's coordinates
    const POINT pointerWanted  = scene.host.DipPointToScreenPoint(D2D1::Point2F(30.0f, 130.0f - drawn));
    scene.TouchLift(fake, 14u);
    Require(keyboard && keyboardAnchor.x == keyboardWanted.x && keyboardAnchor.y == keyboardWanted.y,
            std::format("the keyboard context-menu anchor is where the button is drawn (observed ({}, {}), expected ({}, {}))",
                        keyboardAnchor.x,
                        keyboardAnchor.y,
                        keyboardWanted.x,
                        keyboardWanted.y)
                .c_str());
    Require(pointer && anchor.x == pointerWanted.x && anchor.y == pointerWanted.y,
            std::format("the pointer context-menu anchor is where the point is drawn (observed ({}, {}), expected ({}, {}))",
                        anchor.x,
                        anchor.y,
                        pointerWanted.x,
                        pointerWanted.y)
                .c_str());
}

// W5.7 review L7: a ScrollPanel that leaves its host while it bounces back from an overscroll, and is attached again, rests
// inside its range: the host's own frames land it, and then ask for nothing.
void TestScrollFeelPanelDetachedInABounceRestsInItsRange()
{
    PanScene scene(false);
    FakePointers fake;
    uint64_t tickMs = 50'000u;
    scene.host.DebugSetAnimationClockForTest(tickMs);
    const auto restoreClock = wil::scope_exit([&] { scene.host.DebugSetAnimationClockForTest(std::nullopt); });
    // A slow pull down past the top (samples 100 ms apart: no fling), lifted: the content springs back from the overscroll.
    scene.TouchDrag(fake, 14u, POINT{100, 110}, {POINT{100, 120}, POINT{100, 180}}, 10'000u, 100u);
    scene.TouchLift(fake, 14u);
    tickMs += 16u;
    scene.host.DebugSetAnimationClockForTest(tickMs);
    static_cast<void>(scene.host.DebugAnimationTickForTest(tickMs));
    const float bouncing = DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*scene.scroll);
    Require(bouncing < -1.0f, std::format("the content is still drawn past the top while it bounces back (drawn {:.3f})", bouncing).c_str());

    auto& root                           = *static_cast<DxUi::Panel*>(scene.host.GetRoot());
    std::unique_ptr<DxUi::Control> taken = root.TakeChild(0u);
    Require(taken.get() == scene.scroll, "the bouncing panel leaves its host");
    scene.host.SetRoot(std::move(taken)); // and comes back, as the root this time
    scene.scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
    bool asking = true;
    for (int frame = 0; frame < 200 && asking; ++frame)
    {
        tickMs += 16u;
        scene.host.DebugSetAnimationClockForTest(tickMs);
        asking = scene.host.DebugAnimationTickForTest(tickMs);
    }
    const float rested = DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*scene.scroll);
    Require(rested == 0.0f && scene.scroll->GetScrollOffset() == 0.0f,
            std::format("W5.7 review L7: the panel attached again rests inside its range (drawn {:.3f})", rested).c_str());
    Require(! asking, "and the host asks for no frame once it rests");
}

// W5.7 review (a): a ScrollPanel's notch springs over frames the HOST schedules: in flight the content stands between where
// it was and where the notch leads; at rest it is there and the host asks for nothing.
void TestScrollFeelPanelWheelSpringRunsOnTheHostsFrames()
{
    PanScene scene(false);
    ApplyWheelScrollLinesForTest(scene.host, 3u);
    uint64_t tickMs = 1'000u;
    scene.host.DebugSetAnimationClockForTest(tickMs);
    const auto restore = wil::scope_exit([&]
    {
        ApplyWheelScrollLinesForTest(scene.host, std::nullopt);
        scene.host.DebugSetAnimationClockForTest(std::nullopt);
    });
    Require(scene.scroll->OnMouseWheel(scene.host, D2D1::Point2F(100.0f, 150.0f), -static_cast<float>(WHEEL_DELTA), 0u), "a notch is handled");
    const float start = scene.scroll->GetScrollOffset();
    std::vector<float> path;
    bool asking = true;
    for (int frame = 0; frame < 200 && asking; ++frame)
    {
        tickMs += 16u;
        scene.host.DebugSetAnimationClockForTest(tickMs);
        asking = scene.host.DebugAnimationTickForTest(tickMs);
        path.push_back(scene.scroll->GetScrollOffset());
    }
    const float rested  = scene.scroll->GetScrollOffset();
    const bool inFlight = std::ranges::any_of(path, [&](float offset) { return offset > start && offset < rested; }) && path.size() > 2u && start < rested;
    Require(inFlight,
            std::format("the host's frames show the content between its start {:.3f} and its rest {:.3f} ({} frames)", start, rested, path.size()).c_str());
    Require(! asking && rested > 0.0f && DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*scene.scroll) == rested,
            "at rest the content stands where the notch led and the host asks for nothing");
}

// W5.7 review (c): a native tap through the host's real WM_POINTER* path selects the Grid row under it, at its release.
// The messages are handed to the host's HandleMessage (never sent or posted: Windows refuses that for pointer messages).
void TestScrollFeelNativeTapSelectsAGridRow()
{
    DxUi::WindowHost host;
    MultiRowGridModel model{40u};
    auto root  = std::make_unique<DxUi::Panel>();
    auto* grid = root->AddChild<DxUi::Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 272.0f));
    grid->SetRowHeightDip(24.0f);
    grid->SetHeaderHeightDip(32.0f);
    grid->SetModel(&model);
    host.SetRoot(std::move(root));
    host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 272.0f));
    const auto send = [&host](UINT message, UINT32 id)
    {
        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, message, MAKEWPARAM(static_cast<WORD>(id), 0u), 0, handled));
    };
    FakePointers fake;
    fake.SetTimeMs(3'000u);
    fake.Touch(6u, POINT{40, 150}, kTouchDown);
    send(WM_POINTERDOWN, 6u);
    Require(! grid->GetPrimarySelectedRow().has_value(), "a native touch press waits for its release before it selects");
    fake.SetTimeMs(3'060u);
    fake.Touch(6u, POINT{41, 152}, kTouchUp);
    send(WM_POINTERUP, 6u);
    Require(grid->GetPrimarySelectedRow().value_or(99u) == 4u, "the native tap selects the row under its press: (150 - 32) / 24 is row 4");
    Require(host.GetCapturedControl() == nullptr, "and its lift leaves no capture");
}

// W5.7 review point 11: a pan chains at the bound, as the wheel does. A drag on an inner panel that cannot move in its
// direction goes to the outer panel that can; a drag the inner panel can follow stays the inner panel's.
void TestScrollFeelPanChainsToTheOuterPanelAtTheBound()
{
    ContactLog innerLogStorage; // outlives the scene, whose probe writes to it
    PanScene scene;
    FakePointers fake;
    auto* inner = scene.scroll->AddChild<DxUi::ScrollPanel>();
    inner->SetBounds(D2D1::RectF(0.0f, 120.0f, 200.0f, 280.0f));
    inner->SetContentHeight(500.0f);
    // The inner panel's content: a child that takes the press, as a list row would.
    inner->AddChild<ContactProbe>(innerLogStorage)->SetBounds(D2D1::RectF(0.0f, 0.0f, 150.0f, 500.0f));
    scene.scroll->SetScrollOffset(100.0f);
    // Samples 200 ms apart: the lift flings nothing, so the second press finds the outer panel at rest (a press on moving
    // content would only catch it).
    scene.TouchDrag(fake, 15u, POINT{100, 60}, {POINT{100, 70}, POINT{100, 100}}, 1'000u, 200u);
    Require(inner->GetScrollOffset() == 0.0f && scene.scroll->GetScrollOffset() == 70.0f,
            std::format("W5.7 review point 11: a drag down on an inner panel at its top pans the outer panel (inner {:.1f}, outer {:.1f})",
                        inner->GetScrollOffset(),
                        scene.scroll->GetScrollOffset())
                .c_str());
    scene.TouchLift(fake, 15u);
    scene.TouchDrag(fake, 13u, POINT{100, 150}, {POINT{100, 140}, POINT{100, 110}}, 2'000u);
    Require(inner->GetScrollOffset() == 30.0f && scene.scroll->GetScrollOffset() == 70.0f,
            std::format("a drag up the inner panel can follow is the inner panel's (inner {:.1f}, outer {:.1f})",
                        inner->GetScrollOffset(),
                        scene.scroll->GetScrollOffset())
                .c_str());
    scene.TouchLift(fake, 13u);
}

// W5.7 re-review, point 14 (b): the same with full motion. At the bound the drag goes to the outer panel while that one can
// move; when no outer scroller can move either, the inner panel keeps the drag and rubber-bands (drawn past its top, the
// outer panel still), then springs back to its top after the lift.
void TestScrollFeelPanAtTheBoundRubberBandsWhenNothingOuterMoves()
{
    ContactLog innerLogStorage; // outlives the scene, whose probe writes to it
    PanScene scene(false);
    FakePointers fake;
    uint64_t tickMs = 50'000u;
    scene.host.DebugSetAnimationClockForTest(tickMs);
    const auto restoreClock = wil::scope_exit([&] { scene.host.DebugSetAnimationClockForTest(std::nullopt); });
    auto* inner             = scene.scroll->AddChild<DxUi::ScrollPanel>();
    inner->SetBounds(D2D1::RectF(0.0f, 120.0f, 200.0f, 280.0f));
    inner->SetContentHeight(500.0f);
    inner->AddChild<ContactProbe>(innerLogStorage)->SetBounds(D2D1::RectF(0.0f, 0.0f, 150.0f, 500.0f));
    scene.scroll->SetScrollOffset(100.0f);
    scene.TouchDrag(fake, 15u, POINT{100, 60}, {POINT{100, 70}, POINT{100, 100}}, 1'000u, 200u);
    Require(DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*inner) == 0.0f && DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*scene.scroll) == 70.0f,
            std::format("with motion, a drag down on an inner panel at its top pans the outer panel that can move (inner drawn {:.1f}, outer drawn {:.1f})",
                        DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*inner),
                        DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*scene.scroll))
                .c_str());
    scene.TouchLift(fake, 15u);
    tickMs += 2'000u;
    scene.host.DebugSetAnimationClockForTest(tickMs);
    static_cast<void>(scene.host.DebugAnimationTickForTest(tickMs));

    scene.scroll->SetScrollOffset(0.0f);
    tickMs += 2'000u;
    scene.host.DebugSetAnimationClockForTest(tickMs);
    static_cast<void>(scene.host.DebugAnimationTickForTest(tickMs));
    Require(DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*scene.scroll) == 0.0f && DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*inner) == 0.0f &&
                ! scene.host.GetCapturedControl(),
            std::format("both panels rest at their tops (outer drawn {:.3f}, inner drawn {:.3f})",
                        DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*scene.scroll),
                        DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*inner))
                .c_str());
    // The inner panel is at 120..280 of the outer content, now drawn there: the press lands on it.
    scene.TouchDrag(fake, 14u, POINT{100, 140}, {POINT{100, 150}, POINT{100, 180}}, 5'000u, 200u);
    const float innerDrawn = DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*inner);
    const float outerDrawn = DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*scene.scroll);
    Require(
        innerDrawn < -1.0f && outerDrawn == 0.0f,
        std::format("point 14 (b): when no outer scroller can move, the inner panel keeps the drag and rubber-bands (inner drawn {:.3f}, outer drawn {:.3f}; "
                    "inner child downs {}, moves {}, capture lost {})",
                    innerDrawn,
                    outerDrawn,
                    innerLogStorage.down,
                    innerLogStorage.move,
                    innerLogStorage.captureLost)
            .c_str());
    Require(innerDrawn > -40.0f, std::format("the rubber band resists: less than the 40 DIP the contact moved ({:.3f})", innerDrawn).c_str());
    Require(inner->GetScrollOffset() == 0.0f, "what the application reads stays at the top");
    scene.TouchLift(fake, 14u);
    for (int frame = 0; frame < 200 && DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*inner) != 0.0f; ++frame)
    {
        tickMs += 16u;
        scene.host.DebugSetAnimationClockForTest(tickMs);
        static_cast<void>(scene.host.DebugAnimationTickForTest(tickMs));
    }
    Require(DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*inner) == 0.0f && DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*scene.scroll) == 0.0f,
            "after the lift the inner panel springs back to its top, the outer one never moved");
}

// A ComboBox list keeps a whole item as its position (W10.1's): a notch is the system's lines of items, and a touchpad's
// fractions move an item as soon as they add up to one item's share of a notch (W5.7 review point 14), not a whole notch.
// A turn the other way starts over.
void TestScrollFeelPopupWheelLinesCarryTheirRemainder()
{
    float remainder = 0.0f;
    Require(DxUi::Detail::TakeWheelLines(remainder, -20.0f, 3u) == 0 && remainder == -20.0f, "half an item's share (40 units) moves nothing yet");
    Require(DxUi::Detail::TakeWheelLines(remainder, -20.0f, 3u) == 1 && remainder == 0.0f, "the second half moves one item down");
    Require(DxUi::Detail::TakeWheelLines(remainder, -120.0f, 3u) == 3, "a whole notch moves the system's three lines");
    Require(DxUi::Detail::TakeWheelLines(remainder, -200.0f, 1u) == 1 && remainder == -80.0f, "one whole notch of 200 units at one line, 80 kept");
    Require(DxUi::Detail::TakeWheelLines(remainder, 100.0f, 1u) == 0 && remainder == 100.0f, "a reversal starts over: the kept part is not owed upward");
    Require(DxUi::Detail::TakeWheelLines(remainder, 100.0f, 2u) == -3 && remainder == 20.0f,
            "and 200 units up at two lines (60 units an item) move three items up, 20 kept");
}

namespace
{
// A flat tree of computed items, 500 unless a test changes the count.
class FlatTreeModel final : public DxUi::ITreeModel
{
public:
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return count;
    }
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& outItem) const override
    {
        outItem.id   = visibleIndex + 1u;
        outItem.text = L"Item";
    }
    [[nodiscard]] std::optional<size_t> FindVisibleItemById(uint64_t itemId) const noexcept override
    {
        if (itemId == 0u || itemId > count)
            return std::nullopt;
        return static_cast<size_t>(itemId - 1u);
    }

    size_t count = 500u;
};

// A grid model of one column whose row count may change, counting every call the grid makes to it.
class CountingGridModel final : public DxUi::IGridModel
{
public:
    explicit CountingGridModel(size_t rows) : rowCount(rows)
    {
    }
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        ++calls;
        return rowCount;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        ++calls;
        return 1u;
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t /*columnIndex*/) const override
    {
        ++calls;
        DxUi::GridColumnDesc column;
        column.id       = L"name";
        column.title    = L"Name";
        column.widthDip = 180.0f;
        return column;
    }
    void GetCellData(size_t /*rowIndex*/, size_t /*columnIndex*/, DxUi::GridCellData& outCell) const override
    {
        ++calls;
        outCell.kind = DxUi::GridCellKind::Text;
        outCell.text = L"Row";
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
    {
        ++calls;
        if (rowId >= rowCount)
            return std::nullopt;
        return static_cast<size_t>(rowId);
    }

    size_t rowCount      = 0u;
    mutable size_t calls = 0u;
};

enum class ScrollerKind : uint8_t
{
    Panel,
    Grid,
    Tree,
};

// A host without a window, motion on, whose root panel holds one 300 x 200 scroller at its top left: a ScrollPanel over
// 1000 DIP, a Grid of 200 rows or a Tree of 500 items. `inPageHost`: the scroller is the page of a PageHost of that size
// (at rest), the root's only child.
class ScrollerScene final
{
public:
    explicit ScrollerScene(ScrollerKind scrollerKind, bool inPageHost = false) : kind(scrollerKind)
    {
        auto theme          = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion = false;
        host.SetTheme(theme);
        auto rootPanel = std::make_unique<DxUi::Panel>();
        if (inPageHost)
        {
            pages = rootPanel->AddChild<DxUi::PageHost>();
            pages->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
        }
        switch (kind)
        {
            case ScrollerKind::Panel:
            {
                auto* panel = Place<DxUi::ScrollPanel>(*rootPanel);
                panel->SetContentHeight(1'000.0f);
                scroller = panel;
                break;
            }
            case ScrollerKind::Grid:
            {
                auto* grid = Place<DxUi::Grid>(*rootPanel);
                grid->SetRowHeightDip(24.0f);
                grid->SetHeaderHeightDip(32.0f);
                grid->SetModel(&gridModel);
                scroller = grid;
                break;
            }
            case ScrollerKind::Tree:
            {
                auto* tree = Place<DxUi::Tree>(*rootPanel);
                tree->SetModel(&treeModel);
                scroller = tree;
                break;
            }
        }
        scroller->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
        host.SetRoot(std::move(rootPanel));
        host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));
        host.DebugSetAnimationClockForTest(tickMs);
    }
    ScrollerScene(const ScrollerScene&)            = delete;
    ScrollerScene& operator=(const ScrollerScene&) = delete;
    ScrollerScene(ScrollerScene&&)                 = delete;
    ScrollerScene& operator=(ScrollerScene&&)      = delete;
    ~ScrollerScene()
    {
        host.DebugSetAnimationClockForTest(std::nullopt);
    }

    void Send(UINT message, UINT32 id)
    {
        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, message, MAKEWPARAM(static_cast<WORD>(id), 0u), 0, handled));
    }
    // Where the content is drawn (the rubber band's overscroll included).
    [[nodiscard]] double Drawn() const noexcept
    {
        switch (kind)
        {
            case ScrollerKind::Panel: return DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*static_cast<const DxUi::ScrollPanel*>(scroller));
            case ScrollerKind::Grid: return static_cast<const DxUi::Grid*>(scroller)->DebugGetVerticalScrollOffsetDip();
            case ScrollerKind::Tree: return static_cast<const DxUi::Tree*>(scroller)->DebugGetVerticalScrollOffsetDip();
        }
        return 0.0;
    }
    [[nodiscard]] DxUi::Detail::ScrollFeelAccess::VerticalRoom Room() const noexcept
    {
        switch (kind)
        {
            case ScrollerKind::Panel: return DxUi::Detail::ScrollFeelAccess::GetVerticalRoom(*static_cast<const DxUi::ScrollPanel*>(scroller));
            case ScrollerKind::Grid: return DxUi::Detail::ScrollFeelAccess::GetVerticalRoom(*static_cast<const DxUi::Grid*>(scroller));
            case ScrollerKind::Tree: return DxUi::Detail::ScrollFeelAccess::GetVerticalRoom(*static_cast<const DxUi::Tree*>(scroller));
        }
        return {};
    }
    [[nodiscard]] bool InRange() const noexcept
    {
        const double drawn = Drawn();
        return drawn >= 0.0 && drawn <= Room().maximum;
    }
    // One host frame, 16 ms later: whether the host asks for another.
    bool Frame()
    {
        tickMs += 16u;
        host.DebugSetAnimationClockForTest(tickMs);
        return host.DebugAnimationTickForTest(tickMs);
    }
    [[nodiscard]] const char* Name() const noexcept
    {
        switch (kind)
        {
            case ScrollerKind::Panel: return "ScrollPanel";
            case ScrollerKind::Grid: return "Grid";
            case ScrollerKind::Tree: return "Tree";
        }
        return "";
    }

    ScrollerKind kind;
    DxUi::WindowHost host;
    MultiRowGridModel gridModel{200u};
    FlatTreeModel treeModel;
    DxUi::PageHost* pages   = nullptr;
    DxUi::Control* scroller = nullptr;
    uint64_t tickMs         = 50'000u;

private:
    template <typename TControl> TControl* Place(DxUi::Panel& root)
    {
        if (! pages)
            return root.AddChild<TControl>();
        auto page           = std::make_unique<TControl>();
        TControl* const raw = page.get();
        pages->SetPage(std::move(page));
        return raw;
    }
};

enum class LeaveKind : uint8_t
{
    HideSelf,
    HideAncestor,
    Remove,
    DisableSelf,
    DisableAncestor,
};

[[nodiscard]] const char* LeaveName(LeaveKind leave) noexcept
{
    switch (leave)
    {
        case LeaveKind::HideSelf: return "hidden";
        case LeaveKind::HideAncestor: return "hidden through its parent";
        case LeaveKind::Remove: return "removed";
        case LeaveKind::DisableSelf: return "disabled";
        case LeaveKind::DisableAncestor: return "disabled through its parent";
    }
    return "";
}
} // namespace

// W5.7 re-review M-a: a Grid, a Tree or a ScrollPanel hidden, removed or disabled (itself or through an ancestor) in the
// middle of a touch pan that pulls it past its top ends that pan at once: shown, added or enabled again, its first frame
// draws the content inside its range and the host asks for no frame; its pan is no held gesture; a pen hovering with the
// contact's pointer id pans nothing; and a wheel notch runs the spring (the axis was not left panning).
void TestScrollFeelScrollerLeavingMidPanEndsThePan()
{
    for (const ScrollerKind kind : {ScrollerKind::Panel, ScrollerKind::Grid, ScrollerKind::Tree})
    {
        for (const LeaveKind leave : {LeaveKind::HideSelf, LeaveKind::HideAncestor, LeaveKind::Remove, LeaveKind::DisableSelf, LeaveKind::DisableAncestor})
        {
            ScrollerScene scene(kind);
            FakePointers fake;
            const std::string what = std::format("{} {} mid-pan", scene.Name(), LeaveName(leave));
            constexpr UINT32 kId   = 7u;
            fake.SetTimeMs(10'000u);
            fake.Touch(kId, POINT{60, 100}, kTouchDown);
            scene.Send(WM_POINTERDOWN, kId);
            DWORD at = 10'000u;
            for (const LONG y : {110, 130, 150, 170})
            {
                at += 100u;
                fake.SetTimeMs(at);
                fake.Touch(kId, POINT{60, y}, kTouchMove);
                scene.Send(WM_POINTERUPDATE, kId);
            }
            Require(scene.Drawn() < -1.0, std::format("{}: the pan pulls the content past its top (drawn {:.3f})", what, scene.Drawn()).c_str());
            Require(DxUi::HeldPressAccess::PressIsHeldGesture(scene.scroller), std::format("{}: the started pan is a held gesture", what).c_str());

            auto* root = static_cast<DxUi::Panel*>(scene.host.GetRoot());
            switch (leave)
            {
                case LeaveKind::HideSelf: scene.scroller->SetVisible(false); break;
                case LeaveKind::HideAncestor: root->SetVisible(false); break;
                case LeaveKind::DisableSelf: scene.scroller->SetEnabled(false); break;
                case LeaveKind::DisableAncestor: root->SetEnabled(false); break;
                case LeaveKind::Remove:
                {
                    std::unique_ptr<DxUi::Control> taken = root->TakeChild(0u);
                    Require(taken.get() == scene.scroller, "the scroller leaves its host");
                    Require(! DxUi::HeldPressAccess::PressIsHeldGesture(scene.scroller),
                            std::format("W5.7 re-review M-a: {}: its pan is no held gesture once it left", what).c_str());
                    scene.host.SetRoot(std::move(taken)); // and comes back, as the root this time
                    scene.scroller->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
                    break;
                }
            }
            if (leave != LeaveKind::Remove)
            {
                Require(! DxUi::HeldPressAccess::PressIsHeldGesture(scene.scroller),
                        std::format("W5.7 re-review M-a: {}: its pan is no held gesture while it is out of use", what).c_str());
                switch (leave)
                {
                    case LeaveKind::HideSelf: scene.scroller->SetVisible(true); break;
                    case LeaveKind::HideAncestor: root->SetVisible(true); break;
                    case LeaveKind::DisableSelf: scene.scroller->SetEnabled(true); break;
                    case LeaveKind::DisableAncestor: root->SetEnabled(true); break;
                    case LeaveKind::Remove: break;
                }
            }
            const bool asked = scene.Frame();
            Require(
                scene.InRange(),
                std::format("W5.7 re-review M-a: {}: the first frame after it is back draws the content inside its range (drawn {:.3f})", what, scene.Drawn())
                    .c_str());
            Require(! asked && ! scene.Frame(), std::format("W5.7 re-review M-a: {}: at rest the host asks for no frame", what).c_str());
            Require(! DxUi::HeldPressAccess::PressIsHeldGesture(scene.scroller),
                    std::format("W5.7 re-review M-a: {}: its pan is no held gesture afterwards", what).c_str());

            // A pen hovering with the contact's pointer id pans nothing.
            const double before = scene.Drawn();
            fake.Pen(kId, POINT{60, 100}, kPenHover);
            scene.Send(WM_POINTERUPDATE, kId);
            fake.Pen(kId, POINT{60, 40}, kPenHover);
            scene.Send(WM_POINTERUPDATE, kId);
            Require(
                scene.Drawn() == before,
                std::format("W5.7 re-review M-a: {}: a pen hovering with the contact's id pans nothing (drawn {:.3f}, was {:.3f})", what, scene.Drawn(), before)
                    .c_str());
            fake.Pen(kId, POINT{60, 40}, kPenLeave);
            scene.Send(WM_POINTERLEAVE, kId);

            // A wheel notch runs the spring.
            const double start = scene.Drawn();
            static_cast<void>(scene.scroller->OnMouseWheel(scene.host, D2D1::Point2F(60.0f, 100.0f), -static_cast<float>(WHEEL_DELTA), 0u));
            const bool springs = scene.Frame();
            Require(springs && scene.Drawn() > start,
                    std::format("W5.7 re-review M-a: {}: a wheel notch afterwards runs the spring (asked {}, drawn {:.3f} from {:.3f})",
                                what,
                                springs,
                                scene.Drawn(),
                                start)
                        .c_str());
            bool asking = true;
            for (int frame = 0; frame < 200 && asking; ++frame)
                asking = scene.Frame();
            Require(! asking && scene.InRange(), std::format("{}: the spring lands", what).c_str());
        }
    }
}

namespace
{
// A touch contact pressed on the scroller at (60, 100) and pulled down 70 DIP, slowly (no fling), past the content's top.
void PullPastTheTop(FakePointers& fake, DxUi::WindowHost& host, UINT32 id)
{
    const auto send = [&](UINT message)
    {
        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, message, MAKEWPARAM(static_cast<WORD>(id), 0u), 0, handled));
    };
    fake.SetTimeMs(10'000u);
    fake.Touch(id, POINT{60, 100}, kTouchDown);
    send(WM_POINTERDOWN);
    fake.SetTimeMs(10'100u);
    fake.Touch(id, POINT{60, 110}, kTouchMove);
    send(WM_POINTERUPDATE);
    fake.SetTimeMs(10'200u);
    fake.Touch(id, POINT{60, 170}, kTouchMove);
    send(WM_POINTERUPDATE);
}
} // namespace

// W5.7 review of round four (section E): a Grid moved to another host in the middle of a pan that pulls it past its top
// ends that pan at the move: in its new host it is drawn inside its range, holds no gesture, and neither host asks for a frame.
// The same holds for a bounce back from that overscroll after the lift, which no capture carries. Neither case shows that
// Control::PropagateHost's EndGesture is what ends it: with that call removed both still pass (seen; the capture's loss ends
// the pan, and something else on this move path, not found, lands the bounce before the grid is read).
void TestScrollFeelScrollerMovedToAnotherHostMidPanEndsThePan()
{
    for (const bool lifted : {false, true})
    {
        ScrollerScene scene(ScrollerKind::Grid);
        FakePointers fake;
        PullPastTheTop(fake, scene.host, 15u);
        Require(scene.Drawn() < -1.0 && DxUi::HeldPressAccess::PressIsHeldGesture(scene.scroller), "the pan pulls the grid past its top");
        if (lifted)
        {
            fake.Touch(15u, POINT{60, 170}, kTouchUp);
            scene.Send(WM_POINTERUP, 15u);
            static_cast<void>(scene.Frame());
            Require(scene.Drawn() < -1.0 && scene.host.GetCapturedControl() == nullptr,
                    std::format("lifted, the grid bounces back from past its top with no capture held (drawn {:.3f})", scene.Drawn()).c_str());
        }
        DxUi::WindowHost other;
        auto theme          = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion = false;
        other.SetTheme(theme);
        other.DebugSetAnimationClockForTest(scene.tickMs);
        const auto restore = wil::scope_exit([&] { other.DebugSetAnimationClockForTest(std::nullopt); });
        other.SetRoot(static_cast<DxUi::Panel*>(scene.host.GetRoot())->TakeChild(0u));
        // Before any bounds change: a resize clamps the grid's offsets (Grid::OnBoundsChanged), which would land the overscroll too.
        Require(! DxUi::HeldPressAccess::PressIsHeldGesture(scene.scroller) && scene.InRange(),
                std::format("W5.7: moved to another host {}, the grid rests in its range before anything else touches it (drawn {:.3f})",
                            lifted ? "mid-bounce" : "mid-pan",
                            scene.Drawn())
                    .c_str());
        scene.scroller->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
        Require(! DxUi::HeldPressAccess::PressIsHeldGesture(scene.scroller) && scene.InRange(),
                std::format("W5.7 review: a Grid moved to another host {} holds no gesture and rests inside its range (drawn {:.3f})",
                            lifted ? "mid-bounce" : "mid-pan",
                            scene.Drawn())
                    .c_str());
        Require(! other.DebugAnimationTickForTest(scene.tickMs + 16u) && ! scene.Frame(), "and neither host asks for a frame");
        Require(scene.InRange(), std::format("the new host's frame draws it inside its range (drawn {:.3f})", scene.Drawn()).c_str());
    }
}

// W5.7 review of round four (section E): a PageHost switching pages (animated) in the middle of a pan on its Grid page: once
// the switch is over the old page is gone and the host asks for no frame.
void TestScrollFeelPageSwitchMidPanEndsThePan()
{
    DxUi::WindowHost host;
    auto theme          = DxUi::MakeDefaultThemePalette(false);
    theme.reducedMotion = false;
    host.SetTheme(theme);
    MultiRowGridModel model{200u};
    auto root   = std::make_unique<DxUi::Panel>();
    auto* pages = root->AddChild<DxUi::PageHost>();
    pages->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
    auto page  = std::make_unique<DxUi::Grid>();
    auto* grid = page.get();
    grid->SetRowHeightDip(24.0f);
    grid->SetHeaderHeightDip(32.0f);
    grid->SetModel(&model);
    pages->SetPage(std::move(page));
    host.SetRoot(std::move(root));
    host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));
    uint64_t tickMs = 50'000u;
    host.DebugSetAnimationClockForTest(tickMs);
    const auto restore = wil::scope_exit([&]
    {
        host.DebugSetAnimationClockForTest(std::nullopt);
        host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    });
    // The contact is handed to the grid page directly (as the Grid suite's touch tests do), pulled down 70 DIP slowly.
    DxUi::PointerDetails contact;
    contact.device = DxUi::PointerDevice::Touch;
    contact.id     = 16u;
    contact.timeUs = tickMs * 1'000u;
    host.DebugSetPointerDetails(contact);
    static_cast<void>(grid->OnMouseDown(host, D2D1::Point2F(60.0f, 100.0f), false, 0u));
    host.CaptureMouse(grid);
    for (const float y : {110.0f, 170.0f})
    {
        contact.timeUs += 100'000u;
        host.DebugSetPointerDetails(contact);
        static_cast<void>(grid->OnMouseMove(host, D2D1::Point2F(60.0f, y), 0u));
    }
    Require(grid->DebugGetVerticalScrollOffsetDip() < -1.0 && DxUi::HeldPressAccess::PressIsHeldGesture(grid),
            std::format("the pan pulls the grid page past its top (drawn {:.3f})", grid->DebugGetVerticalScrollOffsetDip()).c_str());
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(*grid);
    // An animated switch keeps the outgoing page hosted until its transition ends (it leaves the host, and is destroyed, at
    // the transition's end), but its pan ends at the switch (W5.6 review 3, finding 4): the grid is drawn at its resting offset
    // and holds no gesture right after SetPage, and the capture the pan held is cancelled there, so after landing the host
    // holds no capture (before round three's point 2 it still held the destroyed grid's address).
    pages->SetPage(std::make_unique<DxUi::Panel>());
    Require(pages->HasActiveTransition(), "the switch is animated");
    Require(grid->DebugGetVerticalScrollOffsetDip() >= 0.0 && ! DxUi::HeldPressAccess::PressIsHeldGesture(grid),
            std::format("W5.6 review 3: right after SetPage the outgoing grid rests in its range and holds no gesture (drawn {:.3f})",
                        grid->DebugGetVerticalScrollOffsetDip())
                .c_str());
    Require(host.GetCapturedControl() == nullptr, "W5.6 review 3: right after SetPage the host holds no capture");
    bool asking = true;
    for (int frame = 0; frame < 300 && asking; ++frame)
    {
        tickMs += 16u;
        host.DebugSetAnimationClockForTest(tickMs);
        asking = host.DebugAnimationTickForTest(tickMs);
    }
    Require(! asking && lifetime.expired(),
            std::format(
                "W5.7 review: once the switch is over the old page is gone and the host asks for no frame (asking {}, alive {})", asking, ! lifetime.expired())
                .c_str());
    Require(host.GetCapturedControl() == nullptr, "W5.6 review 3: after landing the host holds no capture (never the destroyed page's grid)");
}

// W5.7 follow-up: a touch drag delivered through the host's HandleMessage pans a ScrollPanel, a Grid and a Tree that are the
// page of a PageHost at rest, as it pans them in the root. (An earlier check that found no pan used a pointer id the test's
// pointer reader does not serve: FakePointers answers ids below 16 only, so its messages read no contact.)
void TestScrollFeelTouchPansAScrollerInAPageHost()
{
    for (const ScrollerKind kind : {ScrollerKind::Panel, ScrollerKind::Grid, ScrollerKind::Tree})
    {
        ScrollerScene scene(kind, true);
        FakePointers fake;
        PullPastTheTop(fake, scene.host, 13u);
        Require(scene.Drawn() < -1.0 && DxUi::HeldPressAccess::PressIsHeldGesture(scene.scroller),
                std::format("W5.7: a touch drag through HandleMessage pans a {} in a PageHost at rest (drawn {:.3f})", scene.Name(), scene.Drawn()).c_str());
        fake.Touch(13u, POINT{60, 170}, kTouchUp);
        scene.Send(WM_POINTERUP, 13u);
        bool asking = true;
        for (int frame = 0; frame < 300 && asking; ++frame)
            asking = scene.Frame();
        Require(! asking && scene.InRange(), std::format("{}: lifted, it bounces back inside its range", scene.Name()).c_str());
    }
}

// W5.6 review 3, finding 4: a ScrollPanel page flinging when the PageHost changes pages (animated) stops at SetPage: one frame
// later it has not moved and the host holds no frame request from it, although the outgoing page stays hosted until landing.
void TestScrollFeelPageSwitchStopsAFling()
{
    ScrollerScene scene(ScrollerKind::Panel, true);
    FakePointers fake;
    // The fake pointer reader knows ids below FakePointers::kIds (16) only.
    fake.SetTimeMs(10'000u);
    fake.Touch(11u, POINT{100, 190}, kTouchDown);
    scene.Send(WM_POINTERDOWN, 11u);
    DWORD at = 10'000u;
    for (LONG y = 182; y >= 126; y -= 8)
    {
        at += 8u;
        fake.SetTimeMs(at);
        fake.Touch(11u, POINT{100, y}, kTouchMove);
        scene.Send(WM_POINTERUPDATE, 11u);
    }
    fake.Touch(11u, POINT{100, 126}, kTouchUp);
    scene.Send(WM_POINTERUP, 11u);
    const double atLift = scene.Drawn();
    static_cast<void>(scene.Frame());
    Require(scene.Drawn() > atLift,
            std::format("a 1000 DIP/s lift flings the ScrollPanel page ({:.3f} after a frame from {:.3f})", scene.Drawn(), atLift).c_str());
    scene.pages->SetPage(std::make_unique<DxUi::Panel>());
    Require(scene.pages->HasActiveTransition(), "the page change is animated");
    const double atSwitch = scene.Drawn();
    static_cast<void>(scene.Frame());
    Require(scene.Drawn() == atSwitch,
            std::format("W5.6 review 3: a fling of the outgoing page stops at SetPage (drawn {:.3f} a frame later, {:.3f} at SetPage)", scene.Drawn(), atSwitch)
                .c_str());
    Require(! scene.host.DebugScheduleHoldsControlForTest(scene.scroller), "W5.6 review 3: the host holds no frame request from the outgoing ScrollPanel");
}

// W5.6 review 3, finding 4: a Grid page in a touch pan (delivered through the host's HandleMessage) pulled past its top when
// the PageHost changes pages: the pan ends at SetPage (the Grid is drawn at its resting offset and holds no gesture), not at
// landing.
void TestScrollFeelPageSwitchEndsATouchPanAtSetPage()
{
    ScrollerScene scene(ScrollerKind::Grid, true);
    FakePointers fake;
    PullPastTheTop(fake, scene.host, 12u);
    Require(scene.Drawn() < -1.0 && DxUi::HeldPressAccess::PressIsHeldGesture(scene.scroller),
            std::format("the touch pan pulls the Grid page past its top (drawn {:.3f})", scene.Drawn()).c_str());
    scene.pages->SetPage(std::make_unique<DxUi::Panel>());
    Require(scene.pages->HasActiveTransition(), "the page change is animated");
    Require(scene.InRange() && ! DxUi::HeldPressAccess::PressIsHeldGesture(scene.scroller),
            std::format("W5.6 review 3: the pan of the outgoing Grid ends at SetPage (drawn {:.3f})", scene.Drawn()).c_str());
}

// W5.7 re-review (L7, not checked by the review): a ScrollPanel hidden while it bounces back from an overscroll rests inside
// its range when it is shown again, and the host asks for no frame.
void TestScrollFeelPanelHiddenInABounceRestsInItsRange()
{
    ScrollerScene scene(ScrollerKind::Panel);
    FakePointers fake;
    // A slow pull down past the top (samples 100 ms apart: no fling), lifted: the content springs back from the overscroll.
    fake.SetTimeMs(10'000u);
    fake.Touch(8u, POINT{60, 100}, kTouchDown);
    scene.Send(WM_POINTERDOWN, 8u);
    fake.SetTimeMs(10'100u);
    fake.Touch(8u, POINT{60, 110}, kTouchMove);
    scene.Send(WM_POINTERUPDATE, 8u);
    fake.SetTimeMs(10'200u);
    fake.Touch(8u, POINT{60, 170}, kTouchMove);
    scene.Send(WM_POINTERUPDATE, 8u);
    fake.Touch(8u, POINT{60, 170}, kTouchUp);
    scene.Send(WM_POINTERUP, 8u);
    static_cast<void>(scene.Frame());
    Require(scene.Drawn() < -1.0, std::format("the content is still drawn past the top while it bounces back (drawn {:.3f})", scene.Drawn()).c_str());
    scene.scroller->SetVisible(false);
    static_cast<void>(scene.Frame());
    scene.scroller->SetVisible(true);
    const bool asked = scene.Frame();
    Require(scene.InRange(),
            std::format("W5.7 re-review: a panel hidden in a bounce is drawn inside its range when shown (drawn {:.3f})", scene.Drawn()).c_str());
    Require(! asked && ! scene.Frame(), "and the host asks for no frame");
}

// W5.7 review of round four, L4: a wheel spring that started 100 DIP above the bottom of its range is never drawn past
// that range once the content shrinks in the middle of it, in a ScrollPanel, a Grid and a Tree: the next frame is drawn
// at or above the new bottom, and the spring settles inside the range.
void TestScrollFeelWheelSpringStaysInsideARangeThatShrank()
{
    for (const ScrollerKind kind : {ScrollerKind::Panel, ScrollerKind::Grid, ScrollerKind::Tree})
    {
        CountingGridModel rows{49u}; // 1176 DIP of rows under a 168 DIP body: about 1000 to scroll
        ScrollerScene scene(kind);
        switch (kind)
        {
            case ScrollerKind::Panel:
                static_cast<DxUi::ScrollPanel*>(scene.scroller)->SetContentHeight(1'200.0f);
                static_cast<DxUi::ScrollPanel*>(scene.scroller)->SetScrollOffset(static_cast<float>(scene.Room().maximum - 100.0));
                break;
            case ScrollerKind::Grid:
                static_cast<DxUi::Grid*>(scene.scroller)->SetModel(&rows);
                static_cast<DxUi::Grid*>(scene.scroller)->DebugSetVerticalScrollOffset(scene.Room().maximum - 100.0);
                break;
            case ScrollerKind::Tree: static_cast<DxUi::Tree*>(scene.scroller)->DebugSetVerticalScrollOffset(scene.Room().maximum - 100.0); break;
        }
        const double before = scene.Room().maximum;
        Require(scene.scroller->OnMouseWheel(scene.host, D2D1::Point2F(60.0f, 100.0f), -static_cast<float>(WHEEL_DELTA), 0u), "a notch is handled");
        Require(scene.Frame(), std::format("{}: the spring runs", scene.Name()).c_str());
        switch (kind)
        {
            case ScrollerKind::Panel: static_cast<DxUi::ScrollPanel*>(scene.scroller)->SetContentHeight(300.0f); break;
            case ScrollerKind::Grid:
                rows.rowCount = 11u;
                static_cast<DxUi::Grid*>(scene.scroller)->NotifyDataChanged();
                break;
            case ScrollerKind::Tree:
                scene.treeModel.count = 10u;
                static_cast<DxUi::Tree*>(scene.scroller)->NotifyDataChanged();
                break;
        }
        static_cast<void>(scene.Frame());
        const double maximum = scene.Room().maximum;
        Require(scene.Drawn() <= maximum + 1e-9 && maximum < before,
                std::format("W5.7 review L4: {}: the frame after the content shrank is drawn inside the new range (drawn {:.3f}, bottom {:.3f}, was {:.3f})",
                            scene.Name(),
                            scene.Drawn(),
                            maximum,
                            before)
                    .c_str());
        bool asking = true;
        for (int frame = 0; frame < 200 && asking; ++frame)
            asking = scene.Frame();
        Require(! asking && scene.InRange(), std::format("{}: and it settles inside the range (drawn {:.3f})", scene.Name(), scene.Drawn()).c_str());
        if (kind == ScrollerKind::Grid)
            static_cast<DxUi::Grid*>(scene.scroller)->SetModel(nullptr);
    }
}

// W5.7 review of round four, L3: ending a Grid's gesture asks nothing of the application's model (it may be going away
// with the window): a Grid hidden in the middle of a pan, or removed from its parent in the middle of a bounce, lands
// inside the range its scroll axis already holds without one model call, and no schedule request is left.
void TestScrollFeelEndingAGestureAsksNoModel()
{
    for (const bool removedInABounce : {false, true})
    {
        CountingGridModel model{200u};
        ScrollerScene scene(ScrollerKind::Grid);
        auto* grid = static_cast<DxUi::Grid*>(scene.scroller);
        grid->SetModel(&model);
        const char* const what = removedInABounce ? "a Grid removed in a bounce" : "a Grid hidden mid-pan";
        FakePointers fake;
        fake.SetTimeMs(10'000u);
        fake.Touch(9u, POINT{60, 100}, kTouchDown);
        scene.Send(WM_POINTERDOWN, 9u);
        fake.SetTimeMs(10'100u);
        fake.Touch(9u, POINT{60, 110}, kTouchMove);
        scene.Send(WM_POINTERUPDATE, 9u);
        fake.SetTimeMs(10'200u);
        fake.Touch(9u, POINT{60, 170}, kTouchMove);
        scene.Send(WM_POINTERUPDATE, 9u);
        if (removedInABounce)
        {
            fake.Touch(9u, POINT{60, 170}, kTouchUp);
            scene.Send(WM_POINTERUP, 9u);
            static_cast<void>(scene.Frame());
        }
        Require(scene.Drawn() < -1.0, std::format("{}: the content is drawn past the top first (drawn {:.3f})", what, scene.Drawn()).c_str());
        std::unique_ptr<DxUi::Control> taken;
        const size_t callsBefore = model.calls;
        if (removedInABounce)
            taken = static_cast<DxUi::Panel*>(scene.host.GetRoot())->TakeChild(0u);
        else
            grid->SetVisible(false);
        const size_t calls = model.calls - callsBefore;
        const double drawn = scene.Drawn();
        Require(calls == 0u, std::format("W5.7 review L3: {}: ending the gesture made no model call ({} calls)", what, calls).c_str());
        Require(drawn >= 0.0 && drawn <= scene.Room().maximum,
                std::format("W5.7 review L3: {}: the content rests inside its range (drawn {:.3f})", what, drawn).c_str());
        Require(! scene.Frame(), std::format("W5.7 review L3: {}: no schedule request is left", what).c_str());
        if (taken)
            taken.reset();
        else
            grid->SetModel(nullptr);
    }
}

// W5.7 re-review L-g: a touch press on a Grid or a Tree row waits for its release to become a tap; a model replaced
// meanwhile replays no tap on the new model at the release. The contact may still pan.
void TestScrollFeelSetModelDropsThePendingTap()
{
    for (const ScrollerKind kind : {ScrollerKind::Grid, ScrollerKind::Tree})
    {
        for (const bool pan : {false, true})
        {
            MultiRowGridModel otherGridModel{200u};
            FlatTreeModel otherTreeModel;
            ScrollerScene scene(kind);
            FakePointers fake;
            const std::string what = std::format("{} whose model is replaced during a touch press", scene.Name());
            fake.SetTimeMs(10'000u);
            fake.Touch(9u, POINT{60, 100}, kTouchDown);
            scene.Send(WM_POINTERDOWN, 9u);
            if (kind == ScrollerKind::Grid)
                static_cast<DxUi::Grid*>(scene.scroller)->SetModel(&otherGridModel);
            else
                static_cast<DxUi::Tree*>(scene.scroller)->SetModel(&otherTreeModel);
            LONG liftY = 101;
            if (pan)
            {
                fake.SetTimeMs(10'100u);
                fake.Touch(9u, POINT{60, 90}, kTouchMove);
                scene.Send(WM_POINTERUPDATE, 9u);
                fake.SetTimeMs(10'200u);
                fake.Touch(9u, POINT{60, 60}, kTouchMove);
                scene.Send(WM_POINTERUPDATE, 9u);
                Require(scene.Drawn() == 30.0, std::format("{}: the contact still pans (drawn {:.3f})", what, scene.Drawn()).c_str());
                liftY = 60;
            }
            fake.SetTimeMs(10'400u);
            fake.Touch(9u, POINT{60, liftY}, kTouchUp);
            scene.Send(WM_POINTERUP, 9u);
            const bool selected = kind == ScrollerKind::Grid ? static_cast<DxUi::Grid*>(scene.scroller)->GetPrimarySelectedRow().has_value()
                                                             : static_cast<DxUi::Tree*>(scene.scroller)->GetSelectedItemId().has_value();
            Require(! selected, std::format("W5.7 re-review L-g: {}: its release replays no tap on the new model", what).c_str());
        }
    }
}

// W5.7 re-review L-d: a ScrollPanel moved in the middle of a fling to a host whose clock is behind (the clock goes back for
// the fling) lands where it was last drawn, not at the fling's start.
void TestScrollFeelFlingOnAClockThatWentBackLandsWhereDrawn()
{
    PanScene scene(false);
    FakePointers fake;
    uint64_t tickMs = 50'000u;
    scene.host.DebugSetAnimationClockForTest(tickMs);
    const auto restoreClock = wil::scope_exit([&] { scene.host.DebugSetAnimationClockForTest(std::nullopt); });
    scene.TouchDrag(fake,
                    12u,
                    POINT{100, 190},
                    {POINT{100, 182}, POINT{100, 174}, POINT{100, 166}, POINT{100, 158}, POINT{100, 150}, POINT{100, 142}, POINT{100, 134}, POINT{100, 126}},
                    10'000u);
    scene.TouchLift(fake, 12u);
    const float atLift = scene.scroll->GetScrollOffset();
    for (int frame = 0; frame < 6; ++frame)
    {
        tickMs += 16u;
        scene.host.DebugSetAnimationClockForTest(tickMs);
        static_cast<void>(scene.host.DebugAnimationTickForTest(tickMs));
    }
    const float drawn = DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*scene.scroll);
    Require(drawn > atLift + 10.0f, std::format("the fling moved the content on ({:.3f} from {:.3f})", drawn, atLift).c_str());

    DxUi::WindowHost other;
    other.SetTheme(scene.host.GetTheme());
    other.DebugSetAnimationClockForTest(1'000u);
    const auto restoreOther              = wil::scope_exit([&] { other.DebugSetAnimationClockForTest(std::nullopt); });
    auto& root                           = *static_cast<DxUi::Panel*>(scene.host.GetRoot());
    std::unique_ptr<DxUi::Control> taken = root.TakeChild(0u);
    Require(taken.get() == scene.scroll, "the flinging panel leaves its host");
    other.SetRoot(std::move(taken));
    scene.scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
    bool asking      = true;
    uint64_t otherMs = 1'000u;
    for (int frame = 0; frame < 10 && asking; ++frame)
    {
        otherMs += 16u;
        other.DebugSetAnimationClockForTest(otherMs);
        asking = other.DebugAnimationTickForTest(otherMs);
    }
    const float landed = DxUi::Detail::ScrollFeelAccess::DrawnScrollOffset(*scene.scroll);
    Require(! asking && landed == drawn,
            std::format("W5.7 re-review L-d: on a clock that went back the fling lands where it was last drawn ({:.3f}), not at its start "
                        "(observed {:.3f}, the lift was at {:.3f})",
                        drawn,
                        landed,
                        atLift)
                .c_str());
}

// W5.7 re-review question 6: a mouse press in a RichTextEditor stops its wheel spring where the text is drawn, so the caret
// goes where the user pressed on what was shown and the text stays there.
void TestScrollFeelPressStopsARichTextEditorSpring()
{
    AttachedHostWindow window;
    auto theme          = window.Host().GetTheme();
    theme.reducedMotion = false;
    window.Host().SetTheme(theme);
    uint64_t tickMs = 1'000u;
    window.Host().DebugSetAnimationClockForTest(tickMs);
    const auto restoreClock = wil::scope_exit([&] { window.Host().DebugSetAnimationClockForTest(std::nullopt); });
    auto owned              = std::make_unique<DxUi::RichTextEditor>(std::wstring(500, L'\n'));
    auto* editor            = owned.get();
    window.Host().SetRoot(std::move(owned));
    Require(PrepareNativeContentForTests(window.Host()), "the editor is prepared");
    Require(editor->OnMouseWheel(window.Host(), {}, -static_cast<float>(WHEEL_DELTA), 0u), "a notch is handled");
    for (int frame = 0; frame < 3; ++frame)
    {
        tickMs += 16u;
        window.Host().DebugSetAnimationClockForTest(tickMs);
        static_cast<void>(editor->Tick(window.Host(), tickMs));
    }
    Require(PrepareNativeContentForTests(window.Host()), "the editor is prepared in flight");
    const float shown = editor->DebugGetState().scrollOffsetDip;
    Require(shown > 0.0f, std::format("the spring has moved the text ({:.3f})", shown).c_str());
    const D2D1_POINT_2F press = D2D1::Point2F(40.0f, 100.0f);
    static_cast<void>(editor->OnMouseDown(window.Host(), press, false, 0u));
    static_cast<void>(editor->OnMouseUp(window.Host(), press, false, 0u));
    bool asked = false;
    for (int frame = 0; frame < 5; ++frame)
    {
        tickMs += 16u;
        window.Host().DebugSetAnimationClockForTest(tickMs);
        asked = editor->Tick(window.Host(), tickMs) || asked;
    }
    Require(editor->DebugGetState().scrollOffsetDip == shown && ! asked,
            std::format("W5.7 re-review: a press stops the editor's wheel spring where the text was shown (offset {:.3f}, shown {:.3f}, asked {})",
                        editor->DebugGetState().scrollOffsetDip,
                        shown,
                        asked)
                .c_str());
    Require(PrepareNativeContentForTests(window.Host()), "the editor is prepared after the press");
    const auto caret = editor->TryGetTextInputCaretRect(window.Host(), editor->GetSelection().caret);
    Require(caret && caret->top <= press.y && caret->bottom >= press.y,
            std::format("the caret is where the user pressed on what was shown (caret {:.3f} to {:.3f}, press at {:.3f})",
                        caret ? caret->top : -1.0f,
                        caret ? caret->bottom : -1.0f,
                        press.y)
                .c_str());
}

namespace
{
// An application's ScrollPanel whose Tick override chains to Panel::Tick, as was correct before W5.7 gave ScrollPanel a Tick.
class PanelTickingScrollPanel final : public DxUi::ScrollPanel
{
public:
    bool Tick(DxUi::ControlHost& host, uint64_t nowTickMs) override
    {
        ++ticks;
        return Panel::Tick(host, nowTickMs);
    }
    size_t ticks = 0u;
};
} // namespace

// W5.7 re-review M-b: the wheel spring of a ScrollPanel subclass whose Tick override calls Panel::Tick (not ScrollPanel::Tick)
// still runs on the host's frames and lands.
void TestScrollFeelSubclassChainingToPanelTickStillScrolls()
{
    DxUi::WindowHost host;
    auto theme          = DxUi::MakeDefaultThemePalette(false);
    theme.reducedMotion = false;
    host.SetTheme(theme);
    auto root   = std::make_unique<DxUi::Panel>();
    auto* panel = root->AddChild<PanelTickingScrollPanel>();
    panel->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
    panel->SetContentHeight(1'000.0f);
    host.SetRoot(std::move(root));
    host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));
    ApplyWheelScrollLinesForTest(host, 3u);
    uint64_t tickMs = 1'000u;
    host.DebugSetAnimationClockForTest(tickMs);
    const auto restore = wil::scope_exit([&]
    {
        ApplyWheelScrollLinesForTest(host, std::nullopt);
        host.DebugSetAnimationClockForTest(std::nullopt);
    });
    Require(panel->OnMouseWheel(host, D2D1::Point2F(100.0f, 100.0f), -static_cast<float>(WHEEL_DELTA), 0u), "a notch is handled");
    bool asking = true;
    for (int frame = 0; frame < 200 && asking; ++frame)
    {
        tickMs += 16u;
        host.DebugSetAnimationClockForTest(tickMs);
        asking = host.DebugAnimationTickForTest(tickMs);
    }
    Require(panel->ticks > 0u && ! asking && panel->GetScrollOffset() == 40.0f,
            std::format("W5.7 re-review M-b: a subclass chaining to Panel::Tick scrolls under the wheel and lands ({} ticks, offset {:.3f}, asking {})",
                        panel->ticks,
                        panel->GetScrollOffset(),
                        asking)
                .c_str());
}

// W5.7 re-review L-a: every key delivered to a Grid ends its pan, a key the Grid does not handle (Escape, a letter)
// included: the content lands inside its range at once and the contact moves nothing afterwards.
void TestScrollFeelEveryKeyEndsAGridPan()
{
    for (const UINT key : {static_cast<UINT>(VK_ESCAPE), static_cast<UINT>('Q')})
    {
        ScrollerScene scene(ScrollerKind::Grid);
        FakePointers fake;
        fake.SetTimeMs(10'000u);
        fake.Touch(11u, POINT{60, 100}, kTouchDown);
        scene.Send(WM_POINTERDOWN, 11u);
        fake.SetTimeMs(10'100u);
        fake.Touch(11u, POINT{60, 110}, kTouchMove);
        scene.Send(WM_POINTERUPDATE, 11u);
        fake.SetTimeMs(10'200u);
        fake.Touch(11u, POINT{60, 170}, kTouchMove);
        scene.Send(WM_POINTERUPDATE, 11u);
        Require(scene.Drawn() < -1.0, "the pan pulls the grid past its top");
        static_cast<void>(scene.scroller->OnKeyDown(scene.host, key, 0u));
        Require(scene.InRange() && ! DxUi::HeldPressAccess::PressIsHeldGesture(scene.scroller),
                std::format("W5.7 re-review L-a: key {:#x} ends the Grid's pan inside its range (drawn {:.3f})", key, scene.Drawn()).c_str());
        const double after = scene.Drawn();
        fake.SetTimeMs(10'300u);
        fake.Touch(11u, POINT{60, 60}, kTouchMove);
        scene.Send(WM_POINTERUPDATE, 11u);
        Require(scene.Drawn() == after, std::format("and the contact moves nothing after key {:#x} (drawn {:.3f})", key, scene.Drawn()).c_str());
        fake.Touch(11u, POINT{60, 60}, kTouchUp);
        scene.Send(WM_POINTERUP, 11u);
    }
}

// W5.7 review of round four, M1: on a focused Grid or Tree, a key the list does not handle (Ctrl held and repeating, a
// letter) leaves a wheel spring alone: it lands on its target to the pixel. A key it handles (Page Down) still stops the
// spring, and the view ends where that key puts it.
void TestScrollFeelUnhandledKeyLeavesAListSpringAlone()
{
    for (const ScrollerKind kind : {ScrollerKind::Grid, ScrollerKind::Tree})
    {
        // Where one notch lands with no key at all.
        double target = 0.0;
        {
            ScrollerScene reference(kind);
            Require(reference.scroller->OnMouseWheel(reference.host, D2D1::Point2F(60.0f, 100.0f), -static_cast<float>(WHEEL_DELTA), 0u), "a notch is handled");
            bool asking = true;
            for (int frame = 0; frame < 200 && asking; ++frame)
                asking = reference.Frame();
            target = reference.Drawn();
            Require(! asking && target > 0.0, std::format("{}: the notch lands below the top ({:.3f})", reference.Name(), target).c_str());
        }
        ScrollerScene scene(kind);
        scene.host.SetFocusControl(scene.scroller, false);
        Require(scene.scroller->OnMouseWheel(scene.host, D2D1::Point2F(60.0f, 100.0f), -static_cast<float>(WHEEL_DELTA), 0u), "a notch is handled");
        bool asking = true;
        for (int frame = 0; frame < 3 && asking; ++frame)
        {
            asking = scene.Frame();
            static_cast<void>(scene.scroller->OnKeyDown(scene.host, VK_CONTROL, MK_CONTROL));
        }
        asking = scene.Frame();
        static_cast<void>(scene.scroller->OnKeyDown(scene.host, 'Q', 0u));
        for (int frame = 0; frame < 200 && asking; ++frame)
            asking = scene.Frame();
        Require(
            ! asking && scene.Drawn() == target,
            std::format("W5.7 review M1: {}: Ctrl repeating and a letter leave the wheel spring alone: it lands on its target (drawn {:.3f}, target {:.3f})",
                        scene.Name(),
                        scene.Drawn(),
                        target)
                .c_str());

        // A handled key during a spring stops it: the view rests where the key put it.
        ScrollerScene handled(kind);
        handled.host.SetFocusControl(handled.scroller, false);
        Require(handled.scroller->OnMouseWheel(handled.host, D2D1::Point2F(60.0f, 100.0f), -static_cast<float>(WHEEL_DELTA), 0u), "a notch is handled");
        Require(handled.Frame(), std::format("{}: the spring runs", handled.Name()).c_str());
        static_cast<void>(handled.scroller->OnKeyDown(handled.host, VK_NEXT, 0u));
        const double keyed = handled.Drawn();
        bool moving        = true;
        for (int frame = 0; frame < 200 && moving; ++frame)
            moving = handled.Frame();
        Require(! moving && handled.Drawn() == keyed && handled.InRange(),
                std::format("W5.7 review M1: {}: Page Down during a spring stops it where the key put the view (drawn {:.3f}, after the key {:.3f})",
                            handled.Name(),
                            handled.Drawn(),
                            keyed)
                    .c_str());
    }
}

// W5.7 re-review L-b: every mouse press stops a moving list where it is drawn, a middle press and the third press of a
// triple click included, in a ScrollPanel, a Grid and a Tree, during a wheel spring and during a fling.
void TestScrollFeelEveryMousePressStopsAMovingList()
{
    for (const ScrollerKind kind : {ScrollerKind::Panel, ScrollerKind::Grid, ScrollerKind::Tree})
    {
        for (const bool fling : {false, true})
        {
            for (const bool middle : {true, false})
            {
                ScrollerScene scene(kind);
                FakePointers fake;
                const std::string what =
                    std::format("{}: a {} press during a {}", scene.Name(), middle ? "middle" : "triple-click", fling ? "fling" : "wheel spring");
                if (fling)
                {
                    DWORD at = 10'000u;
                    fake.SetTimeMs(at);
                    fake.Touch(10u, POINT{60, 190}, kTouchDown);
                    scene.Send(WM_POINTERDOWN, 10u);
                    for (LONG y = 182; y >= 126; y -= 8)
                    {
                        at += 8u;
                        fake.SetTimeMs(at);
                        fake.Touch(10u, POINT{60, y}, kTouchMove);
                        scene.Send(WM_POINTERUPDATE, 10u);
                    }
                    fake.Touch(10u, POINT{60, 126}, kTouchUp);
                    scene.Send(WM_POINTERUP, 10u);
                }
                else
                {
                    Require(scene.scroller->OnMouseWheel(scene.host, D2D1::Point2F(60.0f, 100.0f), -static_cast<float>(WHEEL_DELTA), 0u), "a notch is handled");
                }
                Require(scene.Frame(), std::format("{}: the list moves", what).c_str());
                scene.host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
                if (middle)
                    static_cast<void>(scene.scroller->OnMouseMiddleDown(scene.host, D2D1::Point2F(60.0f, 100.0f), 0u));
                else
                    static_cast<void>(scene.scroller->OnMouseTripleClick(scene.host, D2D1::Point2F(60.0f, 100.0f), false, 0u));
                const double stopped = scene.Drawn();
                const bool asked     = scene.Frame();
                Require(! asked && scene.Drawn() == stopped && scene.InRange(),
                        std::format("W5.7 re-review L-b: {} stops the list where it is drawn (asked {}, drawn {:.3f}, stopped at {:.3f})",
                                    what,
                                    asked,
                                    scene.Drawn(),
                                    stopped)
                            .c_str());
                if (middle)
                    static_cast<void>(scene.scroller->OnMouseMiddleUp(scene.host, D2D1::Point2F(60.0f, 100.0f), 0u));
                else
                    static_cast<void>(scene.scroller->OnMouseUp(scene.host, D2D1::Point2F(60.0f, 100.0f), false, 0u));
                if (scene.host.GetCapturedControl())
                    scene.host.ReleaseMouseCapture();
            }
        }
    }
}
#pragma warning(pop)
