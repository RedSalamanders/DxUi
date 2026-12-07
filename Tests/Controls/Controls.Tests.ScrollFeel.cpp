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

#include <cmath>
#include <format>
#include <memory>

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

// Menu popups and ComboBox popups share only the notch accumulation (their position models are W10.1's): a fraction of a
// notch waits for the rest, a notch scrolls the system's lines, and a turn the other way starts over.
void TestScrollFeelMenuNotchesCarryTheirRemainder()
{
    float remainder = 0.0f;
    Require(DxUi::Detail::NotchScrollDip(remainder, -60.0f, 3u, 20.0) == 0.0, "half a notch scrolls nothing yet");
    Require(DxUi::Detail::NotchScrollDip(remainder, -60.0f, 3u, 20.0) == 60.0, "the second half completes a notch: three 20 DIP items down");
    Require(DxUi::Detail::NotchScrollDip(remainder, -200.0f, 1u, 20.0) == 20.0 && remainder == -80.0f, "one whole notch of 200 units, 80 kept");
    Require(DxUi::Detail::NotchScrollDip(remainder, 100.0f, 1u, 20.0) == 0.0 && remainder == 100.0f,
            "a reversal starts over: the kept part is not owed upward");
    Require(DxUi::Detail::NotchScrollDip(remainder, 100.0f, 2u, 20.0) == -40.0 && remainder == 80.0f, "and an upward notch scrolls up");
}
#pragma warning(pop)
