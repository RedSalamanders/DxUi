#pragma once
// Touch and pen contacts on the EmbeddedHost (plan W5.8; Specs/UI/UI_InputAndAccessibility.md, "Touch and pen contacts"):
// DispatchPointer carries the pointer's identity and kind (PointerEvent::pointer, API revision 6) to the control that
// handles it, two contacts down at once keep separate capture, a canceled contact ends only itself, a Cancel naming no contact
// leaves a secondary contact alone, pointer id 0 is never tracked, the barrel button is decided at the press, and a touch
// under a pen in range is rejected. Included once, from Embedded.Tests.Embedded.cpp (GraphicsFixture, Check, Hr, StoppedTestClock).
#include "Support.Tests.PointerContacts.h"

#include <memory>

namespace EmbeddedPointerContacts
{
using PointerContactsTest::ContactLog;
using PointerContactsTest::ContactProbe;

// Scenes are owned in place and never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4623 4625 4626 5026 5027)
// An EmbeddedHost at 96 DPI on the suite's WARP device: two probes, one above the other, and two Sliders below them.
class ContactScene final
{
public:
    explicit ContactScene(ID3D11Device* device)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(device, graphics), "contact scene graphics pool");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "contact scene attachment");
        auto theme          = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion = true;
        view.Controls().SetTheme(theme);
        auto root = std::make_unique<DxUi::Panel>();
        upper     = root->AddChild<ContactProbe>(upperLog);
        upper->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 100.0f));
        lower = root->AddChild<ContactProbe>(lowerLog);
        lower->SetBounds(D2D1::RectF(0.0f, 120.0f, 200.0f, 220.0f));
        first = root->AddChild<DxUi::Slider>();
        first->SetBounds(D2D1::RectF(0.0f, 240.0f, 220.0f, 288.0f));
        first->SetValue(50.0);
        second = root->AddChild<DxUi::Slider>();
        second->SetBounds(D2D1::RectF(0.0f, 300.0f, 220.0f, 348.0f));
        second->SetValue(50.0);
        view.Controls().SetRoot(std::move(root));
        Hr(view.Prepare(320, 360), "prepare the contact scene");
    }
    ~ContactScene()
    {
        view.Detach();
    }
    bool Dispatch(DxUi::PointerAction action, float x, float y, const DxUi::PointerDetails& pointer)
    {
        DxUi::PointerEvent event{action, x, y};
        event.pointer = pointer;
        return view.DispatchPointer(event);
    }
    [[nodiscard]] static DxUi::PointerDetails Touch(uint32_t id) noexcept
    {
        return DxUi::PointerDetails{.device = DxUi::PointerDevice::Touch, .id = id};
    }

    DxUi::EmbeddedHost view;
    ContactLog upperLog;
    ContactLog lowerLog;
    ContactProbe* upper  = nullptr;
    ContactProbe* lower  = nullptr;
    DxUi::Slider* first  = nullptr;
    DxUi::Slider* second = nullptr;
};
#pragma warning(pop)

[[nodiscard]] inline bool SameDetails(const DxUi::PointerDetails& a, const DxUi::PointerDetails& b) noexcept
{
    return a.device == b.device && a.id == b.id && a.pressure == b.pressure && a.tiltXDegrees == b.tiltXDegrees && a.tiltYDegrees == b.tiltYDegrees &&
           a.confident == b.confident && a.barrel == b.barrel && a.inverted == b.inverted;
}

// Gate clause "embedded dispatch round-trips identity and kind": the control reads exactly the pointer the application
// dispatched, on each press, move and release, and so does the host afterwards. A mouse event names no contact.
__declspec(noinline) inline void TestPointerContactsEmbeddedDispatchRoundTripsIdentityAndKind(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    const DxUi::PointerDetails pen{.device       = DxUi::PointerDevice::Pen,
                                   .id           = 41u,
                                   .pressure     = 0.25f,
                                   .tiltXDegrees = -12.0f,
                                   .tiltYDegrees = 33.0f,
                                   .confident    = true,
                                   .barrel       = false,
                                   .inverted     = true};
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, pen), "a pen press is handled");
    Check(SameDetails(scene.upperLog.downDetails, pen), "W5.8 gate: the control reads the dispatched pen's identity, kind, pressure and tilt unchanged");
    DxUi::PointerDetails moved = pen;
    moved.pressure             = 0.75f;
    moved.tiltXDegrees         = 5.0f;
    Check(scene.Dispatch(DxUi::PointerAction::Move, 50.0f, 40.0f, moved), "the pen moves");
    Check(SameDetails(scene.upperLog.lastDetails, moved), "each move carries its own pressure and tilt");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 50.0f, 40.0f, moved), "the pen lifts");
    Check(scene.upperLog.up == 1u && SameDetails(scene.upperLog.lastDetails, moved), "the release reads it too");
    Check(SameDetails(scene.view.Controls().GetPointerDetails(), moved), "and the host keeps the pointer of the event it handled");
    Check(scene.view.Controls().GetPointerDevice() == DxUi::PointerDevice::Pen, "GetPointerDevice reads the same pointer");

    // A lifted pen stays in range (and would reject a touch) until it leaves.
    Check(DxUi::PointerContactAccess::TrackedContacts(scene.view.Controls()) == 1u, "the lifted pen is still in range");
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Leave, 0.0f, 0.0f, pen));
    Check(DxUi::PointerContactAccess::TrackedContacts(scene.view.Controls()) == 0u, "the pen that left range is forgotten");

    const DxUi::PointerDetails touch{.device = DxUi::PointerDevice::Touch, .id = 9u, .confident = false};
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 150.0f, touch), "a touch press is handled");
    Check(SameDetails(scene.lowerLog.downDetails, touch), "the control reads the touch contact's identity and confidence");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 150.0f, touch), "the touch lifts");
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Leave, 40.0f, 150.0f, touch));
    Check(DxUi::PointerContactAccess::TrackedContacts(scene.view.Controls()) == 0u, "no contact remains");

    Check(scene.view.DispatchPointer({DxUi::PointerAction::Down, 40.0f, 40.0f}), "a mouse press is handled");
    Check(scene.upperLog.downDetails.device == DxUi::PointerDevice::Mouse && scene.upperLog.downDetails.id == 0u,
          "an event that names no pointer is the mouse");
    Check(scene.view.DispatchPointer({DxUi::PointerAction::Up, 40.0f, 40.0f}), "the mouse releases");
    Check(DxUi::PointerContactAccess::TrackedContacts(scene.view.Controls()) == 0u, "the mouse is never a tracked contact");
}

// Gate clause "two simultaneous contacts keep separate capture", embedded: each contact drags its own Slider, and Cancel
// with a contact's id ends that contact only.
__declspec(noinline) inline void TestPointerContactsEmbeddedTwoContactsKeepSeparateCapture(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    const D2D1_RECT_F firstThumb  = scene.first->DebugGetThumbRect();
    const D2D1_RECT_F secondThumb = scene.second->DebugGetThumbRect();
    const float firstY            = (firstThumb.top + firstThumb.bottom) * 0.5f;
    const float secondY           = (secondThumb.top + secondThumb.bottom) * 0.5f;
    Check(scene.Dispatch(DxUi::PointerAction::Down, (firstThumb.left + firstThumb.right) * 0.5f, firstY, ContactScene::Touch(1u)),
          "the first contact presses the first Slider");
    Check(scene.Dispatch(DxUi::PointerAction::Down, (secondThumb.left + secondThumb.right) * 0.5f, secondY, ContactScene::Touch(2u)),
          "the second contact presses the second while the first holds");
    const DxUi::ControlHost& host = scene.view.Controls();
    Check(DxUi::PointerContactAccess::ContactCapture(host, 1u) == scene.first && host.GetCapturedControl() == scene.first,
          "the first contact holds the host's capture");
    Check(DxUi::PointerContactAccess::ContactCapture(host, 2u) == scene.second, "W5.8 gate: the second contact holds a capture of its own");
    Check(scene.first->DebugGetTouchHaloProgress() == 1.0f && scene.second->DebugGetTouchHaloProgress() == 1.0f, "both Sliders show their touch halo");

    Check(scene.Dispatch(DxUi::PointerAction::Move, 4.0f, firstY, ContactScene::Touch(1u)), "the first contact drags");
    Check(scene.first->GetValue() < 10.0 && scene.second->GetValue() == 50.0, "only its Slider moves");
    Check(scene.Dispatch(DxUi::PointerAction::Move, 216.0f, secondY, ContactScene::Touch(2u)), "the second contact drags");
    Check(scene.second->GetValue() > 90.0 && scene.first->GetValue() < 10.0, "only its Slider moves");

    Check(scene.Dispatch(DxUi::PointerAction::Cancel, 216.0f, secondY, ContactScene::Touch(2u)), "the second contact is canceled");
    Check(scene.second->DebugGetTouchHaloProgress() == 0.0f && DxUi::PointerContactAccess::ContactCapture(host, 2u) == nullptr, "its Slider loses its gesture");
    Check(host.GetCapturedControl() == scene.first && scene.first->DebugGetTouchHaloProgress() == 1.0f, "the first contact still drags its own");
    Check(scene.Dispatch(DxUi::PointerAction::Move, 30.0f, firstY, ContactScene::Touch(1u)), "and drags on");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 30.0f, firstY, ContactScene::Touch(1u)), "and lifts");
    Check(host.GetCapturedControl() == nullptr && DxUi::PointerContactAccess::TrackedContacts(host) == 0u, "no contact and no capture remain");
}

// Palm rejection, embedded: while the application's pen is in range a touch is not handled and reaches no control.
__declspec(noinline) inline void TestPointerContactsEmbeddedTouchUnderAHoveringPenIsRejected(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    const DxUi::PointerDetails pen{.device = DxUi::PointerDevice::Pen, .id = 5u};
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Move, 150.0f, 230.0f, pen));
    Check(! scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, ContactScene::Touch(6u)), "a touch while the pen hovers is not handled");
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 40.0f, ContactScene::Touch(6u)));
    Check(scene.upperLog.down == 0u && scene.upperLog.up == 0u, "and reaches no control");
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Leave, 150.0f, 230.0f, pen));
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, ContactScene::Touch(7u)), "after the pen leaves a touch presses");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 40.0f, ContactScene::Touch(7u)), "and lifts");
    Check(scene.upperLog.down == 1u && scene.upperLog.up == 1u, "as a click");
}

// Review finding 9: a Cancel that names no contact (the application's WM_CANCELMODE or its own capture loss) never ends a
// live secondary contact's gesture. Review 4, M1: while a contact is pressed as primary it is the mouse's Cancel and is
// consumed, so the primary gesture goes on too; the application ends a contact with that contact's own Cancel.
__declspec(noinline) inline void TestPointerContactsEmbeddedCancelWithoutAContactKeepsTheSecondary(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    const DxUi::ControlHost& host = scene.view.Controls();
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, ContactScene::Touch(1u)), "the first contact presses the upper control");
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 150.0f, ContactScene::Touch(2u)), "the second presses the lower control");
    Check(scene.view.DispatchPointer({DxUi::PointerAction::Cancel, 0.0f, 0.0f}), "the application cancels without naming a contact");
    Check(scene.upperLog.captureLost == 0u && host.GetCapturedControl() == scene.upper,
          "W5.8 review 4 M1: a Cancel naming no contact leaves the primary contact's gesture");
    Check(scene.Dispatch(DxUi::PointerAction::Cancel, 40.0f, 40.0f, ContactScene::Touch(1u)), "the application cancels the first contact");
    Check(scene.upperLog.captureLost == 1u && host.GetCapturedControl() == nullptr, "the primary contact's gesture ends");
    Check(scene.lowerLog.captureLost == 0u && DxUi::PointerContactAccess::ContactCapture(host, 2u) == scene.lower,
          "W5.8 finding 9: the live secondary contact keeps its gesture");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 150.0f, ContactScene::Touch(2u)), "and lifts");
    Check(scene.lowerLog.up == 1u, "as a click");
}

// Review finding 10: pointer id 0 names no contact: a touch or pen event without an id is never tracked, so it can neither
// hold a slot of its own nor reject a touch, and it acts as the mouse does.
__declspec(noinline) inline void TestPointerContactsEmbeddedPointerIdZeroIsNeverTracked(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    const DxUi::ControlHost& host = scene.view.Controls();
    const DxUi::PointerDetails anonymousPen{.device = DxUi::PointerDevice::Pen, .id = 0u};
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Move, 150.0f, 230.0f, anonymousPen));
    Check(DxUi::PointerContactAccess::TrackedContacts(host) == 0u, "W5.8 finding 10: a pen with no id is never tracked");
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, ContactScene::Touch(6u)), "so it rejects no touch");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 40.0f, ContactScene::Touch(6u)), "which lifts");
    Check(scene.upperLog.down == 1u && scene.upperLog.up == 1u, "as a click");
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Leave, 40.0f, 40.0f, ContactScene::Touch(6u)));
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 150.0f, ContactScene::Touch(0u)), "a touch with no id presses");
    Check(DxUi::PointerContactAccess::TrackedContacts(host) == 0u && host.GetCapturedControl() == scene.lower, "untracked, as the mouse");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 150.0f, ContactScene::Touch(0u)), "and lifts");
    Check(scene.lowerLog.up == 1u && DxUi::PointerContactAccess::TrackedContacts(host) == 0u, "as a click, leaving nothing tracked");
}

// Review finding 8, embedded: the pen's barrel button is the secondary button for a primary contact as for a secondary one,
// decided at the press and kept to the release, and the keys a control reads are built the same way for both roles.
__declspec(noinline) inline void TestPointerContactsEmbeddedButtonIsDecidedAtThePress(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    const DxUi::PointerDetails barrel{.device = DxUi::PointerDevice::Pen, .id = 4u, .pressure = 0.5f, .confident = true, .barrel = true};
    DxUi::PointerDetails released = barrel;
    released.barrel               = false;
    const auto dispatch           = [&](DxUi::PointerAction action, float x, float y, const DxUi::PointerDetails& pointer)
    {
        DxUi::PointerEvent event{action, x, y, MK_SHIFT};
        event.pointer = pointer;
        return scene.view.DispatchPointer(event);
    };
    Check(dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, barrel), "a primary pen presses with its barrel button");
    Check(scene.upperLog.rightDown == 1u && scene.upperLog.down == 0u, "W5.8 finding 8: the primary press is the secondary button");
    Check(dispatch(DxUi::PointerAction::Move, 44.0f, 40.0f, released), "moves with the barrel released");
    Check(dispatch(DxUi::PointerAction::Up, 44.0f, 40.0f, released), "and lifts");
    Check(scene.upperLog.rightUp == 1u && scene.upperLog.up == 0u, "the release keeps the button of the press");
    const UINT primaryDown = scene.upperLog.downModifiers;
    const UINT primaryMove = scene.upperLog.moveModifiers;
    Check((primaryMove & MK_RBUTTON) != 0u && (primaryMove & MK_SHIFT) != 0u, "its moves carry that button and the application's keys");
    static_cast<void>(dispatch(DxUi::PointerAction::Leave, 44.0f, 40.0f, released));

    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 20.0f, ContactScene::Touch(1u)), "a finger presses the upper control");
    Check(dispatch(DxUi::PointerAction::Down, 40.0f, 150.0f, barrel), "a secondary pen presses with its barrel button");
    Check(dispatch(DxUi::PointerAction::Move, 44.0f, 150.0f, released), "moves with the barrel released");
    Check(dispatch(DxUi::PointerAction::Up, 44.0f, 150.0f, released), "and lifts");
    Check(scene.lowerLog.rightDown == 1u && scene.lowerLog.rightUp == 1u && scene.lowerLog.up == 0u, "the secondary pen keeps the button of its press");
    Check(scene.lowerLog.downModifiers == primaryDown && scene.lowerLog.moveModifiers == primaryMove,
          "W5.8 finding 8: a secondary contact's keys are built as a primary contact's");
}

// Review 2, finding 6: a contact the host does not track reaches no control and never falls into the mouse path: the 11th
// contact while ten are down, and a finger still down after a Cancel that named it ended its contact.
__declspec(noinline) inline void TestPointerContactsEmbeddedUntrackedContactReachesNoControl(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    const DxUi::ControlHost& host = scene.view.Controls();
    for (uint32_t id = 1u; id <= 10u; ++id)
        static_cast<void>(scene.Dispatch(DxUi::PointerAction::Down, 260.0f, 10.0f * static_cast<float>(id), ContactScene::Touch(id)));
    Check(DxUi::PointerContactAccess::TrackedContacts(host) == 10u, "ten contacts are down on the empty part of the scene");
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, ContactScene::Touch(11u)));
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Move, 50.0f, 40.0f, ContactScene::Touch(11u)));
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Up, 50.0f, 40.0f, ContactScene::Touch(11u)));
    Check(scene.upperLog.down == 0u && scene.upperLog.move == 0u && scene.upperLog.up == 0u,
          "W5.8 review 2 finding 6: the 11th contact reaches no control (it never falls into the mouse path)");
    Check(DxUi::PointerContactAccess::TrackedContacts(host) == 10u && host.GetCapturedControl() == nullptr, "and the host tracks at most ten");
    for (uint32_t id = 1u; id <= 10u; ++id)
        static_cast<void>(scene.Dispatch(DxUi::PointerAction::Up, 260.0f, 10.0f * static_cast<float>(id), ContactScene::Touch(id)));
    Check(DxUi::PointerContactAccess::TrackedContacts(host) == 0u, "the ten lift");

    // A Cancel naming the contact ends it while the finger is still down: its later events are untracked.
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, ContactScene::Touch(12u)), "a finger presses the upper control");
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Cancel, 40.0f, 40.0f, ContactScene::Touch(12u)));
    Check(scene.upperLog.down == 1u && scene.upperLog.captureLost == 1u && host.GetCapturedControl() == nullptr, "the Cancel ends its press");
    const size_t upperMoves = scene.upperLog.move;
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Move, 44.0f, 150.0f, ContactScene::Touch(12u)));
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Up, 44.0f, 150.0f, ContactScene::Touch(12u)));
    Check(scene.upperLog.move == upperMoves && scene.upperLog.up == 0u && scene.lowerLog.move == 0u && scene.lowerLog.up == 0u &&
              scene.lowerLog.hoverEnter == 0u,
          "W5.8 review 2 finding 6: the finger's events after the reset reach no control, as the mouse or otherwise");
    Check(DxUi::PointerContactAccess::TrackedContacts(host) == 0u, "and nothing is tracked");
}

// Review 2, findings 4 and 5, embedded: one control serves one pointer at a time. The mouse's press, moves and release on a
// control a secondary contact holds are consumed (no second gesture, no click), and a mouse hover over a Slider a contact
// drags never drives it.
__declspec(noinline) inline void TestPointerContactsEmbeddedMouseOnAControlAContactHolds(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    const DxUi::ControlHost& host = scene.view.Controls();
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, ContactScene::Touch(1u)), "a first finger presses the upper control");
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 150.0f, ContactScene::Touch(2u)), "a second finger presses the lower control");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 40.0f, ContactScene::Touch(1u)), "the first finger lifts");
    Check(DxUi::PointerContactAccess::ContactCapture(host, 2u) == scene.lower && host.GetCapturedControl() == nullptr, "the second finger holds its slot");
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Down, 60.0f, 160.0f}));
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Move, 70.0f, 160.0f}));
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Up, 70.0f, 160.0f}));
    Check(scene.lowerLog.down == 1u && scene.lowerLog.up == 0u && scene.lowerLog.move == 0u,
          "W5.8 review 2 finding 4: the mouse's press, move and release on the held control are consumed");
    Check(host.GetCapturedControl() == nullptr && DxUi::PointerContactAccess::ContactCapture(host, 2u) == scene.lower, "and the finger keeps its gesture");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 150.0f, ContactScene::Touch(2u)), "the finger lifts");
    Check(scene.lowerLog.up == 1u && scene.lowerLog.downDetails.device == DxUi::PointerDevice::Touch, "as its own click");

    // A mouse hover over a Slider a secondary contact drags.
    const D2D1_RECT_F thumb = scene.second->DebugGetThumbRect();
    const float grabX       = (thumb.left + thumb.right) * 0.5f;
    const float grabY       = (thumb.top + thumb.bottom) * 0.5f;
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, ContactScene::Touch(3u)), "a finger presses the upper control");
    Check(scene.Dispatch(DxUi::PointerAction::Down, grabX, grabY, ContactScene::Touch(4u)), "another grabs the second Slider");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 40.0f, ContactScene::Touch(3u)), "the first finger lifts");
    const double held = scene.second->GetValue();
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Move, 200.0f, grabY}));
    Check(scene.second->GetValue() == held, "W5.8 review 2 finding 5: a mouse hover over the Slider the finger drags never drives it");
    Check(scene.Dispatch(DxUi::PointerAction::Move, 20.0f, grabY, ContactScene::Touch(4u)), "the finger drags");
    Check(scene.second->GetValue() < held, "and only the finger moves it");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 20.0f, grabY, ContactScene::Touch(4u)), "and lifts");
}

// Review 3, M1 and M2, embedded: a press whose contact lifted in its handler's nested loop (a context menu) takes no capture,
// for the primary contact (the host's capture) and for a secondary contact (its slot).
__declspec(noinline) inline void TestPointerContactsEmbeddedPressThatLiftedInANestedLoopTakesNoCapture(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    const DxUi::ControlHost& host = scene.view.Controls();
    scene.upperLog.onDown = [&](DxUi::ControlHost&) { static_cast<void>(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 40.0f, ContactScene::Touch(1u))); };
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, ContactScene::Touch(1u)), "a finger presses the upper control and lifts in its handler");
    scene.upperLog.onDown = nullptr;
    Check(host.GetCapturedControl() == nullptr && DxUi::PointerContactAccess::TrackedContacts(host) == 0u,
          "W5.8 review 3 M2: the primary press whose contact lifted in a nested loop takes no capture");

    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, ContactScene::Touch(2u)), "a finger holds the upper control");
    const DxUi::PointerDetails pen{.device = DxUi::PointerDevice::Pen, .id = 4u, .pressure = 0.5f, .confident = true, .barrel = true};
    DxUi::PointerDetails lifted = pen;
    lifted.pressure             = 0.0f;
    scene.lowerLog.onDown       = [&](DxUi::ControlHost&) { static_cast<void>(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 150.0f, lifted)); };
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 150.0f, pen), "a secondary pen presses the lower control and lifts in its handler");
    scene.lowerLog.onDown = nullptr;
    Check(DxUi::PointerContactAccess::ContactCapture(host, 4u) == nullptr,
          "W5.8 review 3 M1: the secondary press whose contact lifted in a nested loop holds no slot");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 40.0f, ContactScene::Touch(2u)), "the finger lifts");
}

// Review 3, H1, M3 and M4, embedded: the mouse never drives, presses or ends a primary contact's gesture, and the rest of a
// consumed mouse press stays consumed until its release; a refused contact stays refused after the slot that refused it is
// freed; a middle press on a control a contact holds is consumed.
__declspec(noinline) inline void TestPointerContactsEmbeddedMouseNeverDrivesAPrimaryContactsGesture(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    const DxUi::ControlHost& host = scene.view.Controls();
    const D2D1_RECT_F thumb       = scene.second->DebugGetThumbRect();
    const float grabX             = (thumb.left + thumb.right) * 0.5f;
    const float grabY             = (thumb.top + thumb.bottom) * 0.5f;
    Check(scene.Dispatch(DxUi::PointerAction::Down, grabX, grabY, ContactScene::Touch(1u)), "a finger grabs the second Slider");
    const double held = scene.second->GetValue();
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Move, 200.0f, grabY}));
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Down, 200.0f, grabY, MK_LBUTTON}));
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::MiddleDown, 200.0f, grabY, MK_LBUTTON | MK_MBUTTON}));
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::MiddleUp, 200.0f, grabY, MK_LBUTTON}));
    Check(scene.second->GetValue() == held && host.GetCapturedControl() == scene.second,
          "W5.8 review 3 H1: the mouse's moves and presses never drive nor end the finger's gesture");
    Check(scene.Dispatch(DxUi::PointerAction::Move, 20.0f, grabY, ContactScene::Touch(1u)), "the finger drags");
    Check(scene.second->GetValue() < held, "and still drives its Slider");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 20.0f, grabY, ContactScene::Touch(1u)), "the finger lifts");
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Move, 40.0f, 40.0f, MK_LBUTTON}));
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Up, 40.0f, 40.0f}));
    Check(scene.upperLog.move == 0u && scene.upperLog.up == 0u && scene.upperLog.down == 0u,
          "W5.8 review 3 H1 and M3: the rest of the consumed mouse press reaches no control after the finger lifted");
    Check(scene.view.DispatchPointer({DxUi::PointerAction::Down, 40.0f, 40.0f, MK_LBUTTON}), "the mouse presses again");
    Check(scene.view.DispatchPointer({DxUi::PointerAction::Up, 40.0f, 40.0f}), "and releases");
    Check(scene.upperLog.down == 1u && scene.upperLog.up == 1u, "once its release came the mouse clicks again");

    // A refused contact stays refused; a middle press on a held control is consumed.
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Down, 260.0f, 10.0f, ContactScene::Touch(2u))); // an empty part of the scene
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 150.0f, ContactScene::Touch(3u)));
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Up, 260.0f, 10.0f, ContactScene::Touch(2u)));
    Check(DxUi::PointerContactAccess::ContactCapture(host, 3u) == scene.lower, "a second finger's slot holds the lower control");
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::MiddleDown, 50.0f, 160.0f, MK_MBUTTON}));
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::MiddleUp, 50.0f, 160.0f}));
    Check(scene.lowerLog.middleDown == 0u && scene.lowerLog.middleUp == 0u, "W5.8 review 3 M4: a middle press on the held control is consumed");
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Down, 60.0f, 160.0f, ContactScene::Touch(5u)));
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 150.0f, ContactScene::Touch(3u)));
    const size_t ups = scene.lowerLog.up;
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Move, 70.0f, 160.0f, ContactScene::Touch(5u)));
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Up, 70.0f, 160.0f, ContactScene::Touch(5u)));
    Check(scene.lowerLog.up == ups && scene.lowerLog.move == 0u && scene.lowerLog.down == 1u,
          "W5.8 review 3 M3: a refused contact's move and release never reach the control once its slot is freed");
}

// Review 3, LOW: an embedded pen whose Down the host never saw does not start hovering at its first move in contact (pressure
// or a button held): it reaches no control.
__declspec(noinline) inline void TestPointerContactsEmbeddedPenWithoutADownNeverHovers(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    const DxUi::PointerDetails pen{.device = DxUi::PointerDevice::Pen, .id = 6u, .pressure = 0.4f};
    Check(! scene.Dispatch(DxUi::PointerAction::Move, 40.0f, 40.0f, pen), "a pressed pen's move whose Down never came is not handled");
    Check(scene.upperLog.hoverEnter == 0u && scene.upperLog.move == 0u && DxUi::PointerContactAccess::TrackedContacts(scene.view.Controls()) == 0u,
          "W5.8 review 3: it never starts hovering and reaches no control");
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 40.0f, pen));
    Check(scene.upperLog.up == 0u, "nor does its lift");
}

// A first finger presses an empty part of the scene, a second finger's slot then holds the lower control, and the first lifts.
inline void HoldLowerWithASecondary(ContactScene& scene, uint32_t first, uint32_t second)
{
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Down, 260.0f, 10.0f, ContactScene::Touch(first)));
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 150.0f, ContactScene::Touch(second)));
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Up, 260.0f, 10.0f, ContactScene::Touch(first)));
    Check(DxUi::PointerContactAccess::ContactCapture(scene.view.Controls(), second) == scene.lower, "a second finger's slot holds the lower control");
}

// Review 4, M1: while a contact is pressed as primary, a mouse Cancel (an application releasing its capture after the mouse's
// Up) is consumed like the mouse's other input: the contact keeps its capture and its gesture goes on.
__declspec(noinline) inline void TestPointerContactsEmbeddedMouseCancelKeepsAPrimaryContactsGesture(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    const DxUi::ControlHost& host = scene.view.Controls();
    const D2D1_RECT_F thumb       = scene.second->DebugGetThumbRect();
    const float grabX             = (thumb.left + thumb.right) * 0.5f;
    const float grabY             = (thumb.top + thumb.bottom) * 0.5f;
    Check(scene.Dispatch(DxUi::PointerAction::Down, grabX, grabY, ContactScene::Touch(1u)), "a finger grabs the second Slider");
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Down, 40.0f, 40.0f, MK_LBUTTON}));
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Up, 40.0f, 40.0f}));
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Cancel, 40.0f, 40.0f}));
    Check(host.GetCapturedControl() == scene.second, "W5.8 review 4 M1: a mouse Cancel leaves the finger's capture on its Slider");
    const double held = scene.second->GetValue();
    Check(scene.Dispatch(DxUi::PointerAction::Move, 20.0f, grabY, ContactScene::Touch(1u)), "the finger drags");
    Check(scene.second->GetValue() < held, "W5.8 review 4 M1: and still drives its Slider after the mouse Cancel");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 20.0f, grabY, ContactScene::Touch(1u)), "the finger lifts");
}

// Review 4, M2: a pen whose press was refused is refused only until it lifts: hovering on afterwards it gives the host's hover
// again, and the hover it gave before its press moves on.
__declspec(noinline) inline void TestPointerContactsEmbeddedRefusedPenHoversAgainAfterItsLift(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    HoldLowerWithASecondary(scene, 1u, 2u);
    const DxUi::PointerDetails pen{.device = DxUi::PointerDevice::Pen, .id = 6u};
    const DxUi::PointerDetails pressed{.device = DxUi::PointerDevice::Pen, .id = 6u, .pressure = 0.3f};
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Move, 60.0f, 160.0f, pen));
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Down, 60.0f, 160.0f, pressed));
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Up, 60.0f, 160.0f, pen));
    Check(scene.lowerLog.down == 1u && scene.lowerLog.up == 0u, "the refused pen press and its lift reach no control");
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Move, 60.0f, 40.0f, pen));
    Check(scene.upperLog.hoverEnter == 1u && scene.lowerLog.hoverEnter == scene.lowerLog.hoverLeave,
          "W5.8 review 4 M2: a refused pen hovers normally again after its lift, and its earlier hover is cleared");
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Leave, 60.0f, 40.0f, pen));
    Check(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 150.0f, ContactScene::Touch(2u)), "the slot's finger lifts");
}

// Review 4, L1: the rest of a refused mouse press stays consumed only until the press ends: an application's Cancel instead
// of its Up, and a reset of the host's pointer state, end it too, so the mouse hovers and clicks again.
__declspec(noinline) inline void TestPointerContactsEmbeddedConsumedMousePressEndsAtACancelOrAReset(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    HoldLowerWithASecondary(scene, 1u, 2u);
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Down, 60.0f, 160.0f, MK_LBUTTON}));
    Check(scene.lowerLog.down == 1u, "the mouse's press on the held control is refused");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 150.0f, ContactScene::Touch(2u)), "the slot's finger lifts");
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Cancel, 60.0f, 160.0f}));
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Move, 40.0f, 40.0f}));
    Check(scene.upperLog.hoverEnter == 1u, "W5.8 review 4 L1: after the application's Cancel the mouse hovers again");
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Down, 40.0f, 40.0f, MK_LBUTTON}));
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Up, 40.0f, 40.0f}));
    Check(scene.upperLog.down == 1u && scene.upperLog.up == 1u, "W5.8 review 4 L1: and its next click is delivered");

    HoldLowerWithASecondary(scene, 3u, 4u);
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Down, 60.0f, 160.0f, MK_LBUTTON}));
    Hr(scene.view.Prepare(330, 360), "a new view size resets the host's pointer state");
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Down, 40.0f, 40.0f, MK_LBUTTON}));
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Up, 40.0f, 40.0f}));
    Check(scene.upperLog.down == 2u && scene.upperLog.up == 2u, "W5.8 review 4 L1: after a reset the mouse's next click is delivered");
}

// Review 4, L2: a mouse press the application dispatches inside a contact's press handler, after that contact lifted, is the
// mouse's own: handled, it takes the capture.
__declspec(noinline) inline void TestPointerContactsEmbeddedMousePressInsideAContactsHandlerTakesCapture(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    const DxUi::ControlHost& host = scene.view.Controls();
    bool capturedInHandler        = false;
    scene.upperLog.onDown         = [&](DxUi::ControlHost&)
    {
        scene.upperLog.onDown = nullptr;
        static_cast<void>(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 40.0f, ContactScene::Touch(1u)));
        static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Down, 40.0f, 150.0f, MK_LBUTTON}));
        capturedInHandler = host.GetCapturedControl() == scene.lower;
    };
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, ContactScene::Touch(1u)), "a finger presses the upper control");
    Check(scene.lowerLog.down == 1u, "the mouse's press inside its handler reaches the lower control");
    Check(capturedInHandler, "W5.8 review 4 L2: the mouse's handled press takes the capture though the contact that was being dispatched lifted");
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Up, 40.0f, 150.0f}));
}

// Review 4, L4: a contact pressed while a mouse press a control took is still held (a middle press, which takes no capture)
// is secondary, as when the mouse holds the capture: the mouse's release still reaches its control.
__declspec(noinline) inline void TestPointerContactsEmbeddedContactDuringAHeldMousePressIsSecondary(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::MiddleDown, 40.0f, 150.0f, MK_MBUTTON}));
    Check(scene.lowerLog.middleDown == 1u, "the mouse's middle press reaches the lower control");
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, ContactScene::Touch(1u)), "a finger presses the upper control");
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::MiddleUp, 40.0f, 150.0f}));
    Check(scene.lowerLog.middleUp == 1u, "W5.8 review 4 L4: the held mouse press's release reaches its control though a finger went down meanwhile");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 40.0f, ContactScene::Touch(1u)), "the finger lifts");
    Check(scene.upperLog.down == 1u && scene.upperLog.up == 1u, "the finger's own press and lift reach its control");
}

// Review 5, M-b: only a mouse press a control handled holds the mouse: one on an empty part of the view, whose Up never comes,
// leaves the next touch primary (the host's capture).
__declspec(noinline) inline void TestPointerContactsEmbeddedUnhandledMousePressLeavesTheNextContactPrimary(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    const DxUi::ControlHost& host = scene.view.Controls();
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Down, 260.0f, 10.0f, MK_LBUTTON}));
    Check(host.GetCapturedControl() == nullptr, "a mouse press on an empty part of the view takes no capture");
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, ContactScene::Touch(1u)), "a finger presses the upper control");
    Check(host.GetCapturedControl() == scene.upper, "W5.8 review 5 M-b: a mouse press no control handled leaves the next touch primary");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 40.0f, ContactScene::Touch(1u)), "the finger lifts");
}

// Review 6, L1: a middle press whose handler ran a DxUi menu loop holds nothing afterwards (the popup's capture took its
// release; the embedded host has no button state to learn it later): the loop's end clears the delivering host's flag, and
// the clear sticks because the press was marked before its handler.
__declspec(noinline) inline void TestPointerContactsEmbeddedMenuLoopInAPressHandlerForgetsThePress(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    const DxUi::ControlHost& host = scene.view.Controls();
    scene.lowerLog.onMiddleDown   = [&](DxUi::ControlHost&) { DxUi::EndMenuLoopMouseHold(nullptr); };
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::MiddleDown, 40.0f, 150.0f, MK_MBUTTON}));
    scene.lowerLog.onMiddleDown = nullptr;
    Check(scene.lowerLog.middleDown == 1u, "the mouse's middle press reaches the lower control, whose handler runs a menu loop");
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, ContactScene::Touch(1u)), "a finger presses the upper control");
    Check(host.GetCapturedControl() == scene.upper, "W5.8 review 6 L1: after a menu loop ran in the press's handler, the next touch is primary");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 40.0f, ContactScene::Touch(1u)), "the finger lifts");
}

// Review 6, L1: a press that holds nothing puts back the value the flag had: a handled middle press stays held through a
// press no control handles, so the next touch is secondary.
__declspec(noinline) inline void TestPointerContactsEmbeddedUnhandledPressKeepsAnEarlierHeldButton(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    const DxUi::ControlHost& host = scene.view.Controls();
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::MiddleDown, 40.0f, 150.0f, MK_MBUTTON}));
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Down, 260.0f, 10.0f, MK_LBUTTON | MK_MBUTTON}));
    Check(host.GetCapturedControl() == nullptr, "a press on an empty part of the view takes no capture");
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, ContactScene::Touch(1u)), "a finger presses the upper control");
    Check(host.GetCapturedControl() == nullptr, "W5.8 review 6 L1: an unhandled press keeps an earlier held button: the touch is secondary");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 40.0f, ContactScene::Touch(1u)), "the finger lifts");
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::MiddleUp, 40.0f, 150.0f}));
}

// Review 5, M-a: a DxUi menu opened from inside a touch press's handler on an embedded view (whose application window no DxUi
// host serves) names that contact as its opening contact; its lift, which the menu loop takes, is told to the host silently,
// after which the host tracks no contact and holds no capture, and the application's later Up for it reaches no control.
__declspec(noinline) inline void TestPointerContactsEmbeddedOpeningContactIsTheOneBeingDelivered(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    DxUi::ControlHost& host = scene.view.Controls();
    uint32_t opening        = 0u;
    bool secondButton       = true;
    scene.upperLog.onDown   = [&](DxUi::ControlHost&)
    {
        scene.upperLog.onDown = nullptr;
        opening               = DxUi::MenuLoopOpeningContact(nullptr, &secondButton);
        DxUi::PointerContactAccess::ContactLiftedElsewhere(host, 1u);
    };
    Check(scene.Dispatch(DxUi::PointerAction::Down, 40.0f, 40.0f, ContactScene::Touch(1u)), "a finger presses the upper control");
    Check(opening == 1u, "W5.8 review 5 M-a: inside the press's handler the embedded host's contact is the menu loop's opening contact");
    Check(! secondButton, "and it presses the primary button");
    Check(DxUi::PointerContactAccess::TrackedContacts(host) == 0u && host.GetCapturedControl() == nullptr,
          "W5.8 review 5 M-a: after the loop took its lift the host tracks no contact and holds no capture");
    static_cast<void>(scene.Dispatch(DxUi::PointerAction::Up, 40.0f, 40.0f, ContactScene::Touch(1u)));
    Check(scene.upperLog.up == 0u, "W5.8 review 5 M-a: the application's later Up for the opening contact reaches no control");
    Check(DxUi::MenuLoopOpeningContact(nullptr) == 0u, "outside every delivery no contact opens a menu");
}

// A host that never sees a touch or pen contact allocates no contact table: a mouse press and release alone leave none.
__declspec(noinline) inline void TestPointerContactsEmbeddedMouseAloneAllocatesNoContactTable(GraphicsFixture& gpu)
{
    ContactScene scene(gpu.device.get());
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Down, 40.0f, 150.0f, MK_LBUTTON}));
    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Up, 40.0f, 150.0f}));
    Check(scene.lowerLog.down == 1u && scene.lowerLog.up == 1u, "the click reaches the lower control");
    Check(! DxUi::PointerContactAccess::HasContactTable(scene.view.Controls()),
          "W5.8: a mouse press and release alone leave the embedded host without a contact table");
}

inline void Run(GraphicsFixture& gpu)
{
    TestPointerContactsEmbeddedMouseAloneAllocatesNoContactTable(gpu);
    TestPointerContactsEmbeddedOpeningContactIsTheOneBeingDelivered(gpu);
    TestPointerContactsEmbeddedMouseCancelKeepsAPrimaryContactsGesture(gpu);
    TestPointerContactsEmbeddedRefusedPenHoversAgainAfterItsLift(gpu);
    TestPointerContactsEmbeddedConsumedMousePressEndsAtACancelOrAReset(gpu);
    TestPointerContactsEmbeddedMousePressInsideAContactsHandlerTakesCapture(gpu);
    TestPointerContactsEmbeddedContactDuringAHeldMousePressIsSecondary(gpu);
    TestPointerContactsEmbeddedUnhandledMousePressLeavesTheNextContactPrimary(gpu);
    TestPointerContactsEmbeddedMenuLoopInAPressHandlerForgetsThePress(gpu);
    TestPointerContactsEmbeddedUnhandledPressKeepsAnEarlierHeldButton(gpu);
    TestPointerContactsEmbeddedPressThatLiftedInANestedLoopTakesNoCapture(gpu);
    TestPointerContactsEmbeddedMouseNeverDrivesAPrimaryContactsGesture(gpu);
    TestPointerContactsEmbeddedPenWithoutADownNeverHovers(gpu);
    TestPointerContactsEmbeddedUntrackedContactReachesNoControl(gpu);
    TestPointerContactsEmbeddedMouseOnAControlAContactHolds(gpu);
    TestPointerContactsEmbeddedDispatchRoundTripsIdentityAndKind(gpu);
    TestPointerContactsEmbeddedTwoContactsKeepSeparateCapture(gpu);
    TestPointerContactsEmbeddedTouchUnderAHoveringPenIsRejected(gpu);
    TestPointerContactsEmbeddedCancelWithoutAContactKeepsTheSecondary(gpu);
    TestPointerContactsEmbeddedPointerIdZeroIsNeverTracked(gpu);
    TestPointerContactsEmbeddedButtonIsDecidedAtThePress(gpu);
}
} // namespace EmbeddedPointerContacts
