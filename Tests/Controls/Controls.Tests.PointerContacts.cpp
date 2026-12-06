// Touch and pen contacts on the WindowHost (plan W5.8). The rule: Specs/UI/UI_InputAndAccessibility.md, "Touch and pen
// contacts". Every pointer message is sent with SendMessageW to the host's own non-activating test window, or handed to a
// host without a window; the pointer seam's test reader stands in for GetPointerInfo. Nothing here injects input.
#include "Controls.Tests.PointerContacts.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.PerformanceFixtures.h"
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // scenes are never copied
#include "Embedded.Tests.PerformanceFixtureFx9.h"
#pragma warning(pop)
#include "Support.Tests.PointerContacts.h"
#include "Support/WorkCounters.h"

#include <cmath>
#include <iostream>
#include <memory>

// Scenes and probes are owned in place and never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4623 4625 4626 5026 5027)
namespace
{
using DxUi::Detail::WorkCounterScope;
using PointerContactsTest::ContactLog;
using PointerContactsTest::ContactProbe;
using PointerContactsTest::FakePointers;
using namespace PointerContactsTest; // the flag constants

// A host without a window, whose client point is the screen point: two probes, one above the other.
class ProbeScene final
{
public:
    ProbeScene()
    {
        auto theme          = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion = true;
        host.SetTheme(theme);
        auto root = std::make_unique<DxUi::Panel>();
        upper     = root->AddChild<ContactProbe>(upperLog);
        upper->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 100.0f));
        lower = root->AddChild<ContactProbe>(lowerLog);
        lower->SetBounds(D2D1::RectF(0.0f, 120.0f, 200.0f, 220.0f));
        host.SetRoot(std::move(root));
        // A host without a window has no client area to lay its root out to.
        host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 240.0f));
    }
    // Sends one pointer message for `id`; true when the host handled it (Windows then neither promotes nor sees it).
    bool Send(UINT message, UINT32 id)
    {
        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, message, MAKEWPARAM(static_cast<WORD>(id), 0u), 0, handled));
        return handled;
    }

    DxUi::WindowHost host;
    ContactLog upperLog;
    ContactLog lowerLog;
    ContactProbe* upper = nullptr;
    ContactProbe* lower = nullptr;
};

[[nodiscard]] bool SameDetails(const DxUi::PointerDetails& a, const DxUi::PointerDetails& b) noexcept
{
    return a.device == b.device && a.id == b.id && a.pressure == b.pressure && a.tiltXDegrees == b.tiltXDegrees && a.tiltYDegrees == b.tiltYDegrees &&
           a.confident == b.confident && a.barrel == b.barrel && a.inverted == b.inverted;
}

// A port for building a fixture scene outside its runner: the steps these tests run never use it.
class NullPort final : public PerformanceFixtures::HostPort
{
public:
    bool Pointer(const DxUi::PointerEvent&) override
    {
        return false;
    }
    bool Key(UINT, bool, UINT) override
    {
        return false;
    }
    bool Character(wchar_t, UINT) override
    {
        return false;
    }
    void AdvanceTime(uint64_t) override
    {
    }
    void Resize(UINT, UINT, float) override
    {
    }
    [[nodiscard]] uint64_t NowMs() const noexcept override
    {
        return PerformanceFixtures::kClockOriginMs;
    }
};

// Renders what is pending on a paced test window, as an idle window does between inputs (W3.6, W3.7).
void RenderPending(AttachedHostWindow& window)
{
    MSG message{};
    for (size_t count = 0u; count < 4096u && PeekMessageW(&message, nullptr, 0u, 0u, PM_REMOVE); ++count)
        if (message.message != WM_MOUSELEAVE || message.hwnd != window.Hwnd())
            static_cast<void>(DispatchQueuedMessageForTest(message));
    static_cast<void>(AwaitFrameCreditForTest(window.Host()));
    static_cast<void>(UpdateWindow(window.Hwnd()));
    static_cast<void>(AwaitFrameCreditForTest(window.Host()));
}
} // namespace

// Gate clause "a native touch drag handles 0 promoted mouse messages", on a host without a window: each WM_POINTER* message
// of a touch drag is handled (so DefWindowProc never sees it and Windows promotes nothing), and the control receives the
// press, the moves and the release as one pointer shape that names the contact. A pointer Windows does not know, or a mouse
// in pointer messages, stays Windows'. A mouse message Windows did promote is counted.
void TestPointerContactsTouchDragHandlesNoPromotedMouse()
{
    ProbeScene scene;
    FakePointers fake;
    {
        const WorkCounterScope scope;
        fake.Touch(7u, POINT{50, 50}, kTouchDown);
        Require(scene.Send(WM_POINTERDOWN, 7u), "the host handles the contact's WM_POINTERDOWN");
        Require(scene.upperLog.down == 1u, "the control under the contact receives its press");
        Require(scene.upperLog.downDetails.device == DxUi::PointerDevice::Touch && scene.upperLog.downDetails.id == 7u && scene.upperLog.downDetails.confident,
                "and reads the contact's kind and identity from the host");
        Require(scene.host.GetCapturedControl() == scene.upper, "the first contact holds the host's capture, as a mouse press");
        fake.Touch(7u, POINT{60, 50}, kTouchMove);
        Require(scene.Send(WM_POINTERUPDATE, 7u), "the host handles a move in contact");
        fake.Touch(7u, POINT{150, 50}, kTouchMove);
        Require(scene.Send(WM_POINTERUPDATE, 7u), "and the next");
        fake.Touch(7u, POINT{150, 50}, kTouchUp);
        Require(scene.Send(WM_POINTERUP, 7u), "and the release");
        const auto delta = scope.Delta();
        Require(scene.upperLog.move >= 2u && scene.upperLog.up == 1u && scene.upperLog.captureLost == 0u, "the control receives the drag and its release");
        RequireFloatNear(scene.upperLog.lastPoint.x, 150.0f, 0.0001f, "at the contact's point");
        Require(delta.frame.pointerContactMessages == 4u, "the host counts the four contact messages it handled");
        Require(delta.frame.promotedMouseMessages == 0u, "W5.8 gate: a touch drag handles 0 promoted mouse messages");
        Require(DxUi::PointerContactAccess::TrackedContacts(scene.host) == 0u, "a lifted touch contact is forgotten");
        Require(scene.host.GetCapturedControl() == nullptr, "and its capture released");
    }
    fake.Touch(8u, POINT{50, 50}, kTouchDown);
    fake.Forget(8u);
    Require(! scene.Send(WM_POINTERDOWN, 8u), "a pointer Windows does not know stays Windows'");
    fake.Other(9u, PT_MOUSE, POINT{50, 50}, kTouchDown);
    Require(! scene.Send(WM_POINTERDOWN, 9u), "and so does the mouse in pointer messages: it stays on mouse messages");
    fake.Other(10u, PT_TOUCHPAD, POINT{50, 50}, kTouchDown);
    Require(! scene.Send(WM_POINTERDOWN, 10u), "and a touchpad");
    Require(scene.upperLog.down == 1u, "none of them reaches a control");

    // What promotion looks like: Windows marks a mouse message it made from a contact, and the host counts it.
    struct ExtraInfoRestore final
    {
        LPARAM previous = 0;
        ~ExtraInfoRestore()
        {
            static_cast<void>(SetMessageExtraInfo(previous));
        }
    } restore{SetMessageExtraInfo(static_cast<LPARAM>(0xFF515780u))};
    const WorkCounterScope promoted;
    bool handled = false;
    static_cast<void>(scene.host.HandleMessage(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(50, 50), handled));
    static_cast<void>(scene.host.HandleMessage(nullptr, WM_LBUTTONUP, 0u, MAKELPARAM(50, 50), handled));
    Require(promoted.Delta().frame.promotedMouseMessages == 2u, "the host counts each promoted mouse message it handles");
    Require(scene.host.GetPointerDetails().device == DxUi::PointerDevice::Touch && scene.host.GetPointerDetails().id == 0u,
            "a promoted message names its device and no contact");
}

// Gate clause "a native touch drag on FX9 handles 0 promoted mouse messages": FX9's scene on a non-activating test window.
// The drag's WM_POINTER* messages go through the window procedure; none is left to the application's handler or to
// DefWindowProc, so Windows promotes nothing, and the Grid receives the press.
void TestPointerContactsFx9NativeTouchDragHandlesNoPromotedMouse()
{
    using namespace PerformanceFixtures;
    AttachedHostWindow window(DxUi::WindowHost::PresentationMode::HwndSwapChain, true);
    auto& host          = window.Host();
    auto theme          = host.GetTheme();
    theme.reducedMotion = Fx9::kDefinition.reducedMotion;
    host.SetTheme(theme);
    const Variant& variant = Fx9::kVariants[0];
    RECT outer{};
    RECT client{};
    GetWindowRect(window.Hwnd(), &outer);
    GetClientRect(window.Hwnd(), &client);
    const float scale = host.GetDpi() / 96.0f;
    SetWindowPos(window.Hwnd(),
                 nullptr,
                 0,
                 0,
                 (outer.right - outer.left) - client.right + static_cast<LONG>(std::lround(static_cast<float>(variant.width) * 96.0f / variant.dpi * scale)),
                 (outer.bottom - outer.top) - client.bottom + static_cast<LONG>(std::lround(static_cast<float>(variant.height) * 96.0f / variant.dpi * scale)),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    NullPort port;
    Context context{Host::Window, variant, host, port};
    const std::unique_ptr<Scenario> scene = Fx9::kDefinition.create();
    RequireSucceeded(scene->Build(context), "FX9 builds on the window host");
    scene->Step(context, 0u, 0u); // reveals the Grid's middle row
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    RenderPending(window);
    auto* const grid = dynamic_cast<DxUi::Grid*>(static_cast<DxUi::Panel*>(host.GetRoot())->GetLogicalChild(0u));
    Require(grid != nullptr, "FX9's first control is its Grid");
    Require(! grid->GetPrimarySelectedRow().has_value(), "FX9 starts with no Grid row selected");

    size_t leftToApplication = 0u;
    window.SetApplicationMessageHandler([&leftToApplication](UINT message, WPARAM, LPARAM, LRESULT&)
    {
        if ((message >= WM_POINTERUPDATE && message <= WM_POINTERLEAVE) || message == WM_POINTERCAPTURECHANGED || message == WM_LBUTTONDOWN ||
            message == WM_LBUTTONUP || message == WM_RBUTTONDOWN || message == WM_RBUTTONUP)
            ++leftToApplication;
        return false;
    });
    const D2D1_RECT_F bounds = grid->GetBounds();
    const auto screenPoint   = [&](float xDip, float yDip)
    {
        POINT point{static_cast<LONG>(std::lround(host.DipsToPixels(xDip))), static_cast<LONG>(std::lround(host.DipsToPixels(yDip)))};
        static_cast<void>(ClientToScreen(window.Hwnd(), &point));
        return point;
    };
    const auto send = [&](UINT message, UINT32 id)
    {
        const POINT point = screenPoint(0.0f, 0.0f);
        return SendMessageW(
            window.Hwnd(), message, MAKEWPARAM(static_cast<WORD>(id), 0u), MAKELPARAM(static_cast<short>(point.x), static_cast<short>(point.y)));
    };
    FakePointers fake;
    const float x   = bounds.left + 120.0f;
    const float y   = (bounds.top + bounds.bottom) * 0.5f;
    const UINT32 id = 3u;
    const WorkCounterScope scope;
    fake.Touch(id, screenPoint(x, y), POINTER_FLAG_INRANGE | POINTER_FLAG_PRIMARY | POINTER_FLAG_CONFIDENCE);
    static_cast<void>(send(WM_POINTERENTER, id));
    fake.Touch(id, screenPoint(x, y), kTouchDown);
    static_cast<void>(send(WM_POINTERDOWN, id));
    for (int step = 1; step <= 6; ++step)
    {
        fake.Touch(id, screenPoint(x, y + static_cast<float>(step) * 10.0f), kTouchMove);
        static_cast<void>(send(WM_POINTERUPDATE, id));
        RenderPending(window);
    }
    fake.Touch(id, screenPoint(x, y + 60.0f), kTouchUp);
    static_cast<void>(send(WM_POINTERUP, id));
    fake.Touch(id, screenPoint(x, y + 60.0f), POINTER_FLAG_PRIMARY | POINTER_FLAG_CONFIDENCE);
    static_cast<void>(send(WM_POINTERLEAVE, id));
    RenderPending(window);
    const auto delta = scope.Delta();
    std::cout << "    [W5.8] FX9 window touch drag: " << delta.frame.pointerContactMessages << " contact messages, " << delta.frame.promotedMouseMessages
              << " promoted mouse messages, " << leftToApplication << " left to the application\n";
    Require(delta.frame.pointerContactMessages == 10u, "the host handles all ten pointer messages of the drag");
    Require(leftToApplication == 0u, "none is left to the window's application handler or DefWindowProc, so Windows promotes none");
    Require(delta.frame.promotedMouseMessages == 0u, "W5.8 gate: a native touch drag on FX9 handles 0 promoted mouse messages");
    Require(grid->GetPrimarySelectedRow().has_value(), "and the Grid received the contact's press");
    Require(DxUi::PointerContactAccess::TrackedContacts(host) == 0u, "the contact is forgotten once it leaves");
    window.SetApplicationMessageHandler(nullptr);
}

// Gate clause "two simultaneous contacts keep separate capture": each drags its own Slider; the second contact's capture is
// its own, the first keeps the host's. Each Slider shows its touch halo from the pointer it reads. Keyboard input after the
// contacts is unchanged (FX6 behaviour): the arrow keys step the focused Slider.
void TestPointerContactsTwoContactsKeepSeparateCapture()
{
    DxUi::WindowHost host;
    auto theme          = DxUi::MakeDefaultThemePalette(false);
    theme.reducedMotion = true;
    host.SetTheme(theme);
    auto root    = std::make_unique<DxUi::Panel>();
    auto* first  = root->AddChild<DxUi::Slider>();
    auto* second = root->AddChild<DxUi::Slider>();
    first->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 48.0f));
    second->SetBounds(D2D1::RectF(0.0f, 80.0f, 220.0f, 128.0f));
    first->SetValue(50.0);
    second->SetValue(50.0);
    host.SetRoot(std::move(root));
    host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 140.0f));
    const auto centre = [](const D2D1_RECT_F& rect)
    { return POINT{static_cast<LONG>((rect.left + rect.right) * 0.5f), static_cast<LONG>((rect.top + rect.bottom) * 0.5f)}; };
    const POINT firstThumb  = centre(first->DebugGetThumbRect());
    const POINT secondThumb = centre(second->DebugGetThumbRect());
    const auto send         = [&host](UINT message, UINT32 id)
    {
        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, message, MAKEWPARAM(static_cast<WORD>(id), 0u), 0, handled));
        return handled;
    };

    FakePointers fake;
    fake.Touch(1u, firstThumb, kTouchDown);
    Require(send(WM_POINTERDOWN, 1u), "the first contact presses the first Slider");
    fake.Touch(2u, secondThumb, kTouchDown);
    Require(send(WM_POINTERDOWN, 2u), "the second contact presses the second while the first holds");
    Require(DxUi::PointerContactAccess::TrackedContacts(host) == 2u, "the host tracks both contacts");
    Require(DxUi::PointerContactAccess::ContactCapture(host, 1u) == first && host.GetCapturedControl() == first, "the first contact holds the host's capture");
    Require(DxUi::PointerContactAccess::ContactCapture(host, 2u) == second, "W5.8 gate: the second contact holds a capture of its own");
    RequireFloatNear(first->DebugGetTouchHaloProgress(), 1.0f, 0.0001f, "the first Slider shows its touch halo");
    RequireFloatNear(second->DebugGetTouchHaloProgress(), 1.0f, 0.0001f, "and so does the second, from the pointer its press read");

    fake.Touch(1u, POINT{4, firstThumb.y}, kTouchMove);
    Require(send(WM_POINTERUPDATE, 1u), "the first contact drags");
    Require(first->GetValue() < 10.0 && second->GetValue() == 50.0, "only its Slider moves");
    fake.Touch(2u, POINT{216, secondThumb.y}, kTouchMove);
    Require(send(WM_POINTERUPDATE, 2u), "the second contact drags");
    Require(second->GetValue() > 90.0 && first->GetValue() < 10.0, "only its Slider moves, and the first keeps its value");
    Require(host.GetCapturedControl() == first, "a secondary contact's drag leaves the host's capture with the first");

    fake.Touch(2u, POINT{216, secondThumb.y}, kTouchUp);
    Require(send(WM_POINTERUP, 2u), "the second contact lifts");
    RequireFloatNear(second->DebugGetTouchHaloProgress(), 0.0f, 0.0001f, "its Slider's halo is gone");
    RequireFloatNear(first->DebugGetTouchHaloProgress(), 1.0f, 0.0001f, "while the first still drags");
    Require(host.GetCapturedControl() == first && DxUi::PointerContactAccess::TrackedContacts(host) == 1u, "and still holds the host's capture");
    fake.Touch(1u, POINT{4, firstThumb.y}, kTouchUp);
    Require(send(WM_POINTERUP, 1u), "the first contact lifts");
    Require(host.GetCapturedControl() == nullptr && DxUi::PointerContactAccess::TrackedContacts(host) == 0u, "no contact and no capture remain");

    // Keyboard behaviour is unchanged after touch: the focused Slider steps with the arrow keys.
    host.SetFocusControl(second, false);
    const double before = second->GetValue();
    bool handled        = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_KEYDOWN, VK_LEFT, 1, handled));
    Require(handled && second->GetValue() < before, "the arrow key steps the focused Slider after the contacts");
}

// Gate clause "pen pressure reaches the control unchanged": the pen's pressure, tilt and barrel button reach the control as
// the pointer it reads, on the press and on each move; a hovering pen moves the hover, and a lifted pen stays in range.
void TestPointerContactsPenPressureAndTiltReachTheControl()
{
    ProbeScene scene;
    FakePointers fake;
    fake.Pen(4u, POINT{40, 40}, kPenHover);
    Require(scene.Send(WM_POINTERENTER, 4u), "a pen coming in range is handled");
    Require(scene.Send(WM_POINTERUPDATE, 4u), "and so is its hover");
    Require(scene.upperLog.hoverEnter == 1u && scene.upperLog.lastDetails.device == DxUi::PointerDevice::Pen, "the hovering pen hovers the control");
    Require(scene.upperLog.down == 0u, "without pressing it");

    fake.Pen(4u, POINT{40, 40}, kPenDown, 512u, -30, 45);
    Require(scene.Send(WM_POINTERDOWN, 4u), "the pen presses");
    const DxUi::PointerDetails expected{.device       = DxUi::PointerDevice::Pen,
                                        .id           = 4u,
                                        .pressure     = 0.5f,
                                        .tiltXDegrees = -30.0f,
                                        .tiltYDegrees = 45.0f,
                                        .confident    = true,
                                        .barrel       = false,
                                        .inverted     = false};
    Require(scene.upperLog.down == 1u && SameDetails(scene.upperLog.downDetails, expected), "W5.8 gate: the press reads the pen's pressure and tilt unchanged");
    fake.Pen(4u, POINT{44, 40}, kPenMove, 1024u, 10, -5);
    Require(scene.Send(WM_POINTERUPDATE, 4u), "the pen moves in contact");
    Require(scene.upperLog.lastDetails.pressure == 1.0f && scene.upperLog.lastDetails.tiltXDegrees == 10.0f && scene.upperLog.lastDetails.tiltYDegrees == -5.0f,
            "each move reads the pressure and tilt of its own sample");
    fake.Pen(4u, POINT{44, 40}, kPenMove, 3u, 0, 0, PEN_FLAG_ERASER);
    Require(scene.Send(WM_POINTERUPDATE, 4u), "the pen moves again");
    RequireFloatNear(scene.upperLog.lastDetails.pressure, 3.0f / 1024.0f, 0.0f, "a light touch is exact");
    Require(scene.upperLog.lastDetails.inverted, "and the eraser end is reported");
    fake.Pen(4u, POINT{44, 40}, kPenUp);
    Require(scene.Send(WM_POINTERUP, 4u), "the pen lifts");
    Require(scene.upperLog.up == 1u && DxUi::PointerContactAccess::TrackedContacts(scene.host) == 1u, "a lifted pen is released and stays in range");

    // The barrel button presses the secondary button, as promotion did.
    fake.Pen(4u, POINT{44, 40}, kPenDown, 256u, 0, 0, PEN_FLAG_BARREL);
    Require(scene.Send(WM_POINTERDOWN, 4u), "the pen presses with its barrel button");
    Require(scene.upperLog.rightDown == 1u && scene.upperLog.downDetails.barrel, "the barrel press is a secondary-button press");
    fake.Pen(4u, POINT{44, 40}, kPenUp, 0u, 0, 0, PEN_FLAG_BARREL);
    Require(scene.Send(WM_POINTERUP, 4u), "and lifts");
    Require(scene.upperLog.rightUp == 1u, "as a secondary-button release");

    fake.Pen(4u, POINT{44, 40}, kPenLeave);
    Require(scene.Send(WM_POINTERLEAVE, 4u), "the pen leaves range");
    Require(scene.upperLog.hoverLeave == 1u && DxUi::PointerContactAccess::TrackedContacts(scene.host) == 0u, "its hover ends and the pen is forgotten");
}

// Palm rejection: a contact Windows cancels (POINTER_FLAG_CANCELED) ends as a capture loss and never clicks, whether it held
// the host's capture or one of its own; Windows taking the pointer's capture (WM_POINTERCAPTURECHANGED) ends it the same way.
// A contact Windows does not judge intentional is reported as not confident.
void TestPointerContactsCanceledContactEndsAsCaptureLoss()
{
    ProbeScene scene;
    FakePointers fake;
    fake.Touch(1u, POINT{50, 50}, kTouchDown & ~static_cast<POINTER_FLAGS>(POINTER_FLAG_CONFIDENCE));
    Require(scene.Send(WM_POINTERDOWN, 1u), "a contact presses");
    Require(! scene.upperLog.downDetails.confident, "a contact Windows does not mark confident is reported so");
    fake.Touch(2u, POINT{50, 150}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 2u), "a second contact presses the other control");
    Require(scene.lowerLog.downDetails.confident, "a confident contact is reported so");

    fake.Touch(1u, POINT{52, 50}, kTouchMove | POINTER_FLAG_CANCELED);
    Require(scene.Send(WM_POINTERUPDATE, 1u), "the host handles the canceled contact");
    Require(scene.upperLog.captureLost == 1u && scene.host.GetCapturedControl() == nullptr, "the canceled primary contact's control loses its capture");
    fake.Touch(1u, POINT{52, 50}, kTouchUp | POINTER_FLAG_CANCELED);
    static_cast<void>(scene.Send(WM_POINTERUP, 1u));
    Require(scene.upperLog.up == 0u, "and is never clicked");
    Require(DxUi::PointerContactAccess::ContactCapture(scene.host, 2u) == scene.lower, "the other contact keeps its capture");

    fake.Touch(2u, POINT{50, 150}, kTouchMove | POINTER_FLAG_CANCELED);
    Require(scene.Send(WM_POINTERUPDATE, 2u), "the host handles the second contact's cancel");
    Require(scene.lowerLog.captureLost == 1u && scene.lowerLog.up == 0u, "a canceled secondary contact ends as a capture loss too");
    Require(DxUi::PointerContactAccess::TrackedContacts(scene.host) == 0u, "both contacts are forgotten");

    fake.Touch(3u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 3u), "a new contact presses");
    fake.Forget(3u); // Windows may no longer know a pointer whose capture it moved
    Require(scene.Send(WM_POINTERCAPTURECHANGED, 3u), "the host handles the loss of the contact's capture");
    Require(scene.upperLog.captureLost == 2u && scene.upperLog.up == 0u, "WM_POINTERCAPTURECHANGED ends the contact as a capture loss");
    Require(DxUi::PointerContactAccess::TrackedContacts(scene.host) == 0u && scene.host.GetCapturedControl() == nullptr, "and nothing is held");
    Require(! scene.Send(WM_POINTERCAPTURECHANGED, 3u), "a capture change of a pointer the host does not track stays Windows'");
}

// Palm rejection: while a pen is in range, a touch is a resting hand: it is consumed and reaches no control. Once the pen
// leaves range, touch works again.
void TestPointerContactsTouchUnderAHoveringPenIsRejected()
{
    ProbeScene scene;
    FakePointers fake;
    fake.Pen(5u, POINT{150, 210}, kPenHover);
    Require(scene.Send(WM_POINTERUPDATE, 5u), "a pen hovers");
    fake.Touch(6u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 6u), "the host consumes a touch while the pen is in range");
    fake.Touch(6u, POINT{60, 50}, kTouchMove);
    Require(scene.Send(WM_POINTERUPDATE, 6u), "and its moves");
    fake.Touch(6u, POINT{60, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 6u), "and its release");
    Require(scene.upperLog.down == 0u && scene.upperLog.up == 0u && scene.host.GetCapturedControl() == nullptr, "the rejected touch reaches no control");
    fake.Pen(5u, POINT{150, 210}, kPenLeave);
    Require(scene.Send(WM_POINTERLEAVE, 5u), "the pen leaves range");
    fake.Touch(7u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 7u), "a touch presses after the pen left");
    Require(scene.upperLog.down == 1u, "and reaches its control");
    fake.Touch(7u, POINT{50, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 7u), "and lifts");
    Require(scene.upperLog.up == 1u && DxUi::PointerContactAccess::TrackedContacts(scene.host) == 0u, "as a click");
}

// Handling WM_POINTER ends Windows' press-and-hold right click, so the host makes its own: a primary contact held still
// becomes a secondary-button click at its press point (a context menu opens on that press), after its own press is canceled;
// the rest of the contact is consumed. A contact that moves beyond the slop never becomes one. The timer is not waited for:
// the test fires the hold the host armed.
void TestPointerContactsLongPressClicksTheSecondaryButton()
{
    ProbeScene scene;
    FakePointers fake;
    fake.Touch(1u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a contact presses");
    Require(DxUi::PointerContactAccess::PointerHoldArmed(scene.host), "the host arms the long press");
    fake.Touch(1u, POINT{53, 52}, kTouchMove);
    Require(scene.Send(WM_POINTERUPDATE, 1u), "the contact moves within the slop");
    Require(DxUi::PointerContactAccess::PointerHoldArmed(scene.host), "the long press stays armed");
    DxUi::PointerContactAccess::FirePointerHold(scene.host);
    Require(scene.upperLog.captureLost == 1u, "the long press cancels the contact's own press");
    Require(scene.upperLog.rightDown == 1u && scene.upperLog.rightUp == 1u, "and clicks the secondary button");
    RequireFloatNear(scene.upperLog.lastPoint.x, 50.0f, 0.0001f, "at the press point");
    Require(scene.upperLog.lastDetails.device == DxUi::PointerDevice::Touch && scene.upperLog.lastDetails.id == 1u, "naming the contact");
    const size_t moves = scene.upperLog.move;
    fake.Touch(1u, POINT{90, 50}, kTouchMove);
    Require(scene.Send(WM_POINTERUPDATE, 1u), "the rest of the held contact is handled");
    fake.Touch(1u, POINT{90, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 1u), "including its release");
    Require(scene.upperLog.move == moves && scene.upperLog.up == 0u, "and consumed: no drag and no primary click");
    Require(DxUi::PointerContactAccess::TrackedContacts(scene.host) == 0u, "the held contact is forgotten when it lifts");

    fake.Touch(2u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 2u), "a second contact presses");
    fake.Touch(2u, POINT{70, 50}, kTouchMove);
    Require(scene.Send(WM_POINTERUPDATE, 2u), "and moves beyond the slop");
    Require(! DxUi::PointerContactAccess::PointerHoldArmed(scene.host), "a contact that moves never becomes a long press");
    DxUi::PointerContactAccess::FirePointerHold(scene.host);
    Require(scene.upperLog.rightDown == 1u, "even if a stale timer fires");
    fake.Touch(2u, POINT{70, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 2u), "it lifts");
    Require(scene.upperLog.up == 1u, "as a primary click");
}

// The hover a contact gave ends when it leaves: a touch that lifted and left, and a hovering pen that left range.
void TestPointerContactsLeaveResetsHover()
{
    ProbeScene scene;
    FakePointers fake;
    fake.Touch(1u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a contact presses");
    fake.Touch(1u, POINT{150, 50}, kTouchMove);
    Require(scene.Send(WM_POINTERUPDATE, 1u), "and moves");
    fake.Touch(1u, POINT{150, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 1u), "and lifts");
    Require(scene.upperLog.hoverEnter == 1u, "the contact hovered its control");
    fake.Touch(1u, POINT{150, 50}, POINTER_FLAG_PRIMARY | POINTER_FLAG_CONFIDENCE);
    Require(scene.Send(WM_POINTERLEAVE, 1u), "the host handles the contact's leave");
    Require(scene.upperLog.hoverLeave == 1u, "and the hover ends");

    // A contact that leaves while pressed (the finger slid off the window) cancels its press.
    fake.Touch(2u, POINT{50, 150}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 2u), "a contact presses the lower control");
    fake.Touch(2u, POINT{50, 150}, POINTER_FLAG_INCONTACT | POINTER_FLAG_PRIMARY | POINTER_FLAG_CONFIDENCE);
    Require(scene.Send(WM_POINTERLEAVE, 2u), "and leaves still in contact");
    std::cout << "    [W5.8] leave while pressed: captureLost " << scene.lowerLog.captureLost << ", up " << scene.lowerLog.up << ", hover "
              << scene.lowerLog.hoverEnter << "/" << scene.lowerLog.hoverLeave << '\n';
    Require(scene.lowerLog.captureLost == 1u && scene.lowerLog.up == 0u, "its press is canceled, never released");
    Require(scene.lowerLog.hoverLeave == scene.lowerLog.hoverEnter, "and any hover it gave ends");
    Require(DxUi::PointerContactAccess::TrackedContacts(scene.host) == 0u && scene.host.GetCapturedControl() == nullptr, "nothing is held");
}
#pragma warning(pop)
