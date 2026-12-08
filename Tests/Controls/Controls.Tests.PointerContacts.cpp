// Touch and pen contacts on the WindowHost (plan W5.8). The rule: Specs/UI/UI_InputAndAccessibility.md, "Touch and pen
// contacts". Every pointer message is handed to the window procedure of the host's own non-activating test window, or to a
// host without a window; the pointer seam's test reader stands in for GetPointerInfo. Nothing here injects input, takes
// focus or moves the pointer.
#include "Controls.Tests.PointerContacts.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.PerformanceFixtures.h"
#include "Controls/DxUi.Internal.h"
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // scenes are never copied
#include "Embedded.Tests.PerformanceFixtureFx9.h"
#pragma warning(pop)
#include "Support.Tests.PointerContacts.h"
#include "Support.Tests.UiaTestClient.h"
#include "Support/WorkCounters.h"

#include <cmath>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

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

// A host without a window, whose client point is the screen point: two probes, one above the other, and room for a third.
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
        host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 320.0f));
    }
    // Sends one pointer message for `id`; true when the host handled it (Windows then neither promotes nor sees it).
    bool Send(UINT message, UINT32 id)
    {
        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, message, MAKEWPARAM(static_cast<WORD>(id), 0u), 0, handled));
        return handled;
    }
    // Sends a window message other than a pointer message (a mouse message, WM_CANCELMODE, WM_ACTIVATE).
    bool SendOther(UINT message, WPARAM wParam = 0u, LPARAM lParam = 0)
    {
        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, message, wParam, lParam, handled));
        return handled;
    }
    [[nodiscard]] DxUi::Panel& Root() noexcept
    {
        return *static_cast<DxUi::Panel*>(host.GetRoot());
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

// A non-activating test window with two probes, one above the other; pointer messages carry screen points that the host maps
// through ScreenToClient, and capture goes through SetCapture and ReleaseCapture.
class WindowProbeScene final
{
public:
    WindowProbeScene()
    {
        auto& host          = window.Host();
        auto theme          = host.GetTheme();
        theme.reducedMotion = true;
        host.SetTheme(theme);
        auto root = std::make_unique<DxUi::Panel>();
        upper     = root->AddChild<ContactProbe>(upperLog);
        upper->SetBounds(D2D1::RectF(0.0f, 0.0f, 120.0f, 60.0f));
        lower = root->AddChild<ContactProbe>(lowerLog);
        lower->SetBounds(D2D1::RectF(0.0f, 80.0f, 120.0f, 140.0f));
        host.SetRoot(std::move(root));
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        window.PumpMessages();
    }
    [[nodiscard]] POINT Screen(float xDip, float yDip)
    {
        POINT point{static_cast<LONG>(std::lround(window.Host().DipsToPixels(xDip))), static_cast<LONG>(std::lround(window.Host().DipsToPixels(yDip)))};
        static_cast<void>(ClientToScreen(window.Hwnd(), &point));
        return point;
    }
    LRESULT Send(UINT message, UINT32 id)
    {
        return DeliverPointerMessageForTest(window.Hwnd(), message, MAKEWPARAM(static_cast<WORD>(id), 0u), 0);
    }

    AttachedHostWindow window;
    ContactLog upperLog;
    ContactLog lowerLog;
    ContactProbe* upper = nullptr;
    ContactProbe* lower = nullptr;
};
} // namespace

// Every WM_POINTER* message of a touch drag is handled (so DefWindowProc never sees one and the application gets none), and
// the control receives the press, the moves and the release as one pointer shape that names the contact. A pointer Windows
// does not know, or a mouse or touchpad in pointer messages, stays Windows'. A mouse message Windows did promote is counted.
// The pointer ids here are made up, so Windows could never promote them: the promoted-mouse counter is a secondary check.
void TestPointerContactsTouchDragMessagesAreAllHandled()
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
        Require(delta.frame.promotedMouseMessages == 0u, "secondary: no promoted mouse message reached the host");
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

// FX9's scene on a non-activating test window: the touch drag's WM_POINTER* messages go through the window procedure, every
// one is handled, and none is left to the application's handler or to DefWindowProc; the Grid receives the press. The pointer
// id is made up, so Windows could never promote it: the promoted-mouse counter is a secondary check, and real promotion stays a
// manual check on a touch screen.
void TestPointerContactsFx9NativeTouchDragLeavesNoMessageToWindows()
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
    const double offsetBefore = grid->GetVisibleWorkMetrics().verticalScrollOffsetDip;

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
        return DeliverPointerMessageForTest(
            window.Hwnd(), message, MAKEWPARAM(static_cast<WORD>(id), 0u), MAKELPARAM(static_cast<short>(point.x), static_cast<short>(point.y)));
    };
    // The window's own count of the pointer messages that entered its procedure (review 2 point 7): when the host's counter
    // differs, the message says which side is short.
    size_t pointerEntries = 0u;
    window.SetMessageObserver(
        [](void* context, UINT message, WPARAM, LPARAM) noexcept
    {
        if ((message >= WM_POINTERUPDATE && message <= WM_POINTERLEAVE) || message == WM_POINTERCAPTURECHANGED)
            ++*static_cast<size_t*>(context);
        return false;
    },
        &pointerEntries);
    FakePointers fake;
    const float x            = bounds.left + 120.0f;
    const float y            = (bounds.top + bounds.bottom) * 0.5f;
    const UINT32 id          = 3u;
    const size_t readsBefore = fake.Reads();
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
    const auto delta        = scope.Delta();
    const size_t readsAfter = fake.Reads();
    window.SetMessageObserver(nullptr, nullptr);
    std::cout << "    [W5.8] FX9 window touch drag: " << delta.frame.pointerContactMessages << " contact messages, " << delta.frame.promotedMouseMessages
              << " promoted mouse messages, " << leftToApplication << " left to the application\n";
    const std::string counts = std::format("{} pointer messages entered the window, the host counted {}, the seam was read {} times",
                                           pointerEntries,
                                           delta.frame.pointerContactMessages,
                                           readsAfter - readsBefore);
    Require(pointerEntries == 10u, ("the window receives the ten pointer messages of the drag: " + counts).c_str());
    Require(delta.frame.pointerContactMessages == pointerEntries, ("the host counts each pointer message the window received: " + counts).c_str());
    Require(leftToApplication == 0u, "none is left to the window's application handler or DefWindowProc");
    Require(delta.frame.promotedMouseMessages == 0u, "secondary: no promoted mouse message reached the host");
    // W5.7: a contact that travels past 8 DIP pans the Grid and selects no row; the pan is the Grid receiving the contact.
    Require(std::abs(grid->GetVisibleWorkMetrics().verticalScrollOffsetDip - (offsetBefore - 50.0)) <= 1.0 && ! grid->GetPrimarySelectedRow().has_value(),
            "and the Grid received the contact: its 60 DIP drag panned the Grid 50 DIP (past the 10 DIP takeover, within a pixel) and selected nothing");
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

// Review finding 5: the long press is decided at the lift, from the pointer samples' times (no timer). A primary touch held
// within the slop for the hold time ends as a secondary-button click at its press point after its own press loses its
// capture; nothing happens while it is held, so holding a Slider thumb still and then dragging is an ordinary drag. A second
// contact going down, or the capture ending meanwhile, means no long press.
void TestPointerContactsLongPressEndsAsASecondaryClickOnLift()
{
    {
        ProbeScene scene;
        FakePointers fake;
        fake.SetTimeMs(10000u);
        fake.Touch(1u, POINT{50, 50}, kTouchDown);
        Require(scene.Send(WM_POINTERDOWN, 1u), "a contact presses");
        fake.SetTimeMs(10000u + DxUi::Detail::kPointerHoldMs + 200u);
        fake.Touch(1u, POINT{53, 52}, kTouchMove);
        Require(scene.Send(WM_POINTERUPDATE, 1u), "the contact moves within the slop, past the hold time");
        Require(scene.upperLog.captureLost == 0u && scene.upperLog.rightDown == 0u && scene.host.GetCapturedControl() == scene.upper,
                "nothing happens while it is held");
        fake.Touch(1u, POINT{53, 52}, kTouchUp);
        Require(scene.Send(WM_POINTERUP, 1u), "the contact lifts");
        Require(scene.upperLog.captureLost == 1u && scene.upperLog.up == 0u, "the long press cancels the contact's own press: no primary click");
        Require(scene.upperLog.rightDown == 1u && scene.upperLog.rightUp == 1u, "and clicks the secondary button");
        RequireFloatNear(scene.upperLog.lastPoint.x, 50.0f, 0.0001f, "at the press point");
        Require(scene.upperLog.lastDetails.device == DxUi::PointerDevice::Touch && scene.upperLog.lastDetails.id == 1u, "naming the contact");
        Require(DxUi::PointerContactAccess::TrackedContacts(scene.host) == 0u && scene.host.GetCapturedControl() == nullptr, "nothing is held after it");

        // A short tap, and a held contact that moved beyond the slop, are ordinary clicks.
        fake.SetTimeMs(20000u);
        fake.Touch(2u, POINT{50, 50}, kTouchDown);
        Require(scene.Send(WM_POINTERDOWN, 2u), "a tap presses");
        fake.SetTimeMs(20000u + 100u);
        fake.Touch(2u, POINT{50, 50}, kTouchUp);
        Require(scene.Send(WM_POINTERUP, 2u), "and lifts at once");
        Require(scene.upperLog.up == 1u && scene.upperLog.rightDown == 1u, "as a primary click");
        fake.SetTimeMs(30000u);
        fake.Touch(3u, POINT{50, 50}, kTouchDown);
        Require(scene.Send(WM_POINTERDOWN, 3u), "a contact presses");
        fake.Touch(3u, POINT{70, 50}, kTouchMove);
        Require(scene.Send(WM_POINTERUPDATE, 3u), "moves beyond the slop");
        fake.Touch(3u, POINT{50, 50}, kTouchMove);
        Require(scene.Send(WM_POINTERUPDATE, 3u), "and back");
        fake.SetTimeMs(30000u + 2000u);
        fake.Touch(3u, POINT{50, 50}, kTouchUp);
        Require(scene.Send(WM_POINTERUP, 3u), "and lifts late");
        Require(scene.upperLog.up == 2u && scene.upperLog.rightDown == 1u, "a contact that moved is never a long press");
    }
    {
        // A second contact going down meanwhile (a two-finger gesture) means no long press.
        ProbeScene scene;
        FakePointers fake;
        fake.SetTimeMs(1000u);
        fake.Touch(1u, POINT{50, 50}, kTouchDown);
        Require(scene.Send(WM_POINTERDOWN, 1u), "the first finger presses");
        fake.Touch(2u, POINT{50, 150}, kTouchDown);
        Require(scene.Send(WM_POINTERDOWN, 2u), "a second finger presses");
        fake.Touch(2u, POINT{50, 150}, kTouchUp);
        Require(scene.Send(WM_POINTERUP, 2u), "and lifts");
        fake.SetTimeMs(1000u + 2000u);
        fake.Touch(1u, POINT{50, 50}, kTouchUp);
        Require(scene.Send(WM_POINTERUP, 1u), "the first finger lifts after the hold time");
        Require(scene.upperLog.rightDown == 0u && scene.upperLog.up == 1u && scene.upperLog.captureLost == 0u,
                "W5.8 finding 5: a second press means no long press");
    }
    {
        // The capture ending meanwhile (WM_CANCELMODE) ends the contact: its lift clicks nothing.
        ProbeScene scene;
        FakePointers fake;
        fake.SetTimeMs(1000u);
        fake.Touch(1u, POINT{50, 50}, kTouchDown);
        Require(scene.Send(WM_POINTERDOWN, 1u), "a finger presses");
        static_cast<void>(scene.SendOther(WM_CANCELMODE));
        Require(scene.upperLog.captureLost == 1u, "WM_CANCELMODE cancels its press");
        fake.SetTimeMs(1000u + 2000u);
        fake.Touch(1u, POINT{50, 50}, kTouchUp);
        Require(scene.Send(WM_POINTERUP, 1u), "the finger lifts after the hold time");
        Require(scene.upperLog.rightDown == 0u && scene.upperLog.up == 0u && scene.upperLog.captureLost == 1u,
                "W5.8 finding 5: a lost capture means no long press");
    }
    {
        // Holding a Slider thumb still past the hold time and then dragging is an ordinary drag.
        DxUi::WindowHost host;
        auto theme          = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion = true;
        host.SetTheme(theme);
        auto root    = std::make_unique<DxUi::Panel>();
        auto* slider = root->AddChild<DxUi::Slider>();
        slider->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 48.0f));
        slider->SetValue(50.0);
        host.SetRoot(std::move(root));
        host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 60.0f));
        const D2D1_RECT_F thumb = slider->DebugGetThumbRect();
        const POINT grab{static_cast<LONG>((thumb.left + thumb.right) * 0.5f), static_cast<LONG>((thumb.top + thumb.bottom) * 0.5f)};
        const auto send = [&host](UINT message, UINT32 id)
        {
            bool handled = false;
            static_cast<void>(host.HandleMessage(nullptr, message, MAKEWPARAM(static_cast<WORD>(id), 0u), 0, handled));
            return handled;
        };
        FakePointers fake;
        fake.SetTimeMs(5000u);
        fake.Touch(1u, grab, kTouchDown);
        Require(send(WM_POINTERDOWN, 1u), "a finger grabs the thumb");
        fake.SetTimeMs(5000u + 1500u);
        fake.Touch(1u, grab, kTouchMove);
        Require(send(WM_POINTERUPDATE, 1u), "holds it still past the hold time");
        Require(host.GetCapturedControl() == slider && slider->DebugGetTouchHaloProgress() == 1.0f, "the drag is still on");
        fake.Touch(1u, POINT{200, grab.y}, kTouchMove);
        Require(send(WM_POINTERUPDATE, 1u), "then drags");
        fake.Touch(1u, POINT{200, grab.y}, kTouchUp);
        Require(send(WM_POINTERUP, 1u), "and lifts");
        Require(slider->GetValue() > 80.0, "W5.8 finding 5: holding still and then dragging is an ordinary drag that keeps its value");
    }
}

// Review finding 4: only the contact that gave the host's hover turns its leave into the mouse's leave. A secondary or
// rejected contact's leave after its lift changes nothing for the others; the hover owner's leave, and a hovering pen leaving
// range, end the hover. Windows sends no WM_POINTERLEAVE while a contact is maintained, so there is no leave in contact.
void TestPointerContactsOnlyTheHoverOwnersLeaveEndsHover()
{
    ProbeScene scene;
    FakePointers fake;
    fake.Touch(1u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger presses the upper control");
    fake.Touch(1u, POINT{60, 50}, kTouchMove);
    Require(scene.Send(WM_POINTERUPDATE, 1u), "and drags in it");
    Require(scene.upperLog.hoverEnter == 1u && scene.upperLog.hoverLeave == 0u, "the primary contact hovers its control");

    fake.Touch(2u, POINT{50, 150}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 2u), "a second finger presses the lower control");
    fake.Touch(2u, POINT{50, 150}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 2u), "and lifts");
    fake.Touch(2u, POINT{50, 150}, POINTER_FLAG_PRIMARY | POINTER_FLAG_CONFIDENCE);
    Require(scene.Send(WM_POINTERLEAVE, 2u), "the host handles its leave");
    Require(scene.upperLog.hoverLeave == 0u && scene.host.GetCapturedControl() == scene.upper,
            "W5.8 finding 4: a secondary contact's leave leaves the first contact's hover and drag alone");
    fake.Touch(1u, POINT{62, 50}, kTouchMove);
    Require(scene.Send(WM_POINTERUPDATE, 1u), "the first finger drags on");
    Require(scene.upperLog.hoverEnter == 1u, "with no hover flicker");

    fake.Touch(1u, POINT{62, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 1u), "the first finger lifts");
    fake.Touch(1u, POINT{62, 50}, POINTER_FLAG_PRIMARY | POINTER_FLAG_CONFIDENCE);
    Require(scene.Send(WM_POINTERLEAVE, 1u), "and leaves");
    Require(scene.upperLog.hoverLeave == 1u, "the hover owner's leave ends its hover");

    // A hovering pen gives the hover and its leaving range ends it; a rejected touch's leave meanwhile changes nothing.
    fake.Pen(5u, POINT{50, 150}, kPenHover);
    Require(scene.Send(WM_POINTERUPDATE, 5u), "a pen hovers the lower control");
    Require(scene.lowerLog.hoverEnter == 1u, "and hovers it");
    fake.Touch(6u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 6u), "a resting palm presses");
    fake.Touch(6u, POINT{50, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 6u), "lifts");
    fake.Touch(6u, POINT{50, 50}, POINTER_FLAG_PRIMARY | POINTER_FLAG_CONFIDENCE);
    Require(scene.Send(WM_POINTERLEAVE, 6u), "and leaves");
    Require(scene.lowerLog.hoverLeave == 0u, "a rejected contact's leave leaves the pen's hover alone");
    fake.Pen(5u, POINT{50, 150}, kPenLeave);
    Require(scene.Send(WM_POINTERLEAVE, 5u), "the pen leaves range");
    Require(scene.lowerLog.hoverLeave == 1u && DxUi::PointerContactAccess::TrackedContacts(scene.host) == 0u, "its hover ends");
}

// Review finding 2: a secondary contact's handler that pumps messages (a nested loop) sees each message resolve to its own
// capture: the primary contact's move inside it drags the primary's control, not the secondary's, and the handler's own
// capture calls still act on its contact's slot afterwards. A WM_CANCELMODE inside it ends every capture, each control told
// once, and no control that was told is installed again.
void TestPointerContactsNestedLoopInASecondaryHandlerKeepsEachCapture()
{
    {
        ProbeScene scene;
        FakePointers fake;
        fake.Touch(1u, POINT{50, 50}, kTouchDown);
        Require(scene.Send(WM_POINTERDOWN, 1u), "the first finger presses the upper control");
        bool insideHeld = false, afterHeld = false;
        scene.lowerLog.onDown = [&](DxUi::ControlHost& host)
        {
            host.CaptureMouse(scene.lower);
            insideHeld = host.GetCapturedControl() == scene.lower;
            // A nested loop delivers the first finger's move while the second finger's handler runs.
            fake.Touch(1u, POINT{70, 50}, kTouchMove);
            static_cast<void>(scene.Send(WM_POINTERUPDATE, 1u));
            afterHeld = host.GetCapturedControl() == scene.lower;
        };
        fake.Touch(2u, POINT{50, 150}, kTouchDown);
        Require(scene.Send(WM_POINTERDOWN, 2u), "the second finger presses the lower control");
        scene.lowerLog.onDown = nullptr;
        Require(insideHeld, "the secondary handler's capture call acts on its contact's slot");
        Require(scene.upperLog.move == 1u && scene.lowerLog.move == 0u, "W5.8 finding 2: the nested primary move drags the primary's control");
        RequireFloatNear(scene.upperLog.lastPoint.x, 70.0f, 0.0001f, "at its own point");
        Require(afterHeld, "after the nested loop the handler's capture is its contact's again");
        Require(scene.host.GetCapturedControl() == scene.upper && DxUi::PointerContactAccess::ContactCapture(scene.host, 2u) == scene.lower,
                "each contact keeps its own capture");
    }
    {
        ProbeScene scene;
        FakePointers fake;
        fake.Touch(1u, POINT{50, 50}, kTouchDown);
        Require(scene.Send(WM_POINTERDOWN, 1u), "the first finger presses the upper control");
        scene.lowerLog.onDown = [&](DxUi::ControlHost& host)
        {
            host.CaptureMouse(scene.lower);
            static_cast<void>(scene.SendOther(WM_CANCELMODE));
        };
        fake.Touch(2u, POINT{50, 150}, kTouchDown);
        Require(scene.Send(WM_POINTERDOWN, 2u), "the second finger presses; its handler meets a WM_CANCELMODE");
        scene.lowerLog.onDown = nullptr;
        Require(scene.upperLog.captureLost == 1u && scene.lowerLog.captureLost == 1u, "every capture ends, each control told once");
        Require(scene.host.GetCapturedControl() == nullptr && DxUi::PointerContactAccess::ContactCapture(scene.host, 2u) == nullptr,
                "W5.8 finding 2: no control that was told is installed again");
        Require(DxUi::PointerContactAccess::TrackedContacts(scene.host) == 0u, "both contacts ended");
        fake.Touch(1u, POINT{60, 50}, kTouchMove);
        Require(scene.Send(WM_POINTERUPDATE, 1u), "the first finger's next move is consumed");
        fake.Touch(2u, POINT{60, 150}, kTouchUp);
        Require(scene.Send(WM_POINTERUP, 2u), "and so is the second's release");
        Require(scene.upperLog.move == 0u && scene.lowerLog.up == 0u, "neither reaches a control");
    }
}

// Review finding 3: a contact's role is decided at each of its presses. A pen that came in range while a finger was down
// presses as primary once the finger lifted; while a primary contact is down a hovering pen gives no hover; a touch down while
// the mouse holds the capture is secondary, and the next touch after the mouse's release is primary again.
void TestPointerContactsRoleIsDecidedAtEachPress()
{
    ProbeScene scene;
    FakePointers fake;
    fake.Touch(1u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger presses the upper control");
    fake.Pen(5u, POINT{50, 150}, kPenHover);
    Require(scene.Send(WM_POINTERUPDATE, 5u), "a pen comes in range over the lower control");
    Require(scene.lowerLog.hoverEnter == 0u, "a hovering pen gives no hover while a primary contact is down");
    fake.Touch(1u, POINT{50, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 1u), "the finger lifts");
    fake.Pen(5u, POINT{50, 150}, kPenDown, 512u);
    Require(scene.Send(WM_POINTERDOWN, 5u), "the pen presses the lower control");
    Require(scene.lowerLog.down == 1u && scene.host.GetCapturedControl() == scene.lower,
            "W5.8 finding 3: the pen's press is primary once no other contact is down (the host's capture)");
    fake.Pen(5u, POINT{50, 150}, kPenUp);
    Require(scene.Send(WM_POINTERUP, 5u), "the pen lifts");
    fake.Pen(5u, POINT{50, 50}, kPenHover);
    Require(scene.Send(WM_POINTERUPDATE, 5u), "and hovers the upper control");
    Require(scene.upperLog.hoverEnter == 1u, "a hovering pen gives the hover when no primary contact is down");
    fake.Pen(5u, POINT{50, 50}, kPenLeave);
    Require(scene.Send(WM_POINTERLEAVE, 5u), "the pen leaves range");

    // The mouse holds the capture: a touch then is secondary; after the mouse's release the next touch is primary.
    Require(scene.SendOther(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(50, 50)), "the mouse presses the upper control");
    Require(scene.host.GetCapturedControl() == scene.upper, "and holds the host's capture");
    fake.Touch(2u, POINT{50, 150}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 2u), "a finger presses the lower control");
    Require(DxUi::PointerContactAccess::ContactCapture(scene.host, 2u) == scene.lower && scene.host.GetCapturedControl() == scene.upper,
            "a touch down while the mouse holds the capture keeps a capture of its own");
    Require(scene.SendOther(WM_LBUTTONUP, 0u, MAKELPARAM(50, 50)), "the mouse releases");
    fake.Touch(2u, POINT{50, 150}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 2u), "the finger lifts");
    fake.Touch(3u, POINT{50, 150}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 3u), "the next finger presses");
    Require(scene.host.GetCapturedControl() == scene.lower, "and is primary");
}

// Review finding 7: a press for an id the host still holds as pressed (an end Windows never sent here, or a reused id) starts a
// fresh contact after ending the old one properly; a primary contact or a pen in range that Windows no longer reports is ended
// before a new press's role depends on it.
void TestPointerContactsStaleAndReusedContactsEndProperly()
{
    ProbeScene scene;
    FakePointers fake;
    fake.Touch(1u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger presses the upper control");
    fake.Forget(1u); // its end never reached the window
    fake.Touch(2u, POINT{50, 150}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 2u), "another finger presses the lower control");
    Require(scene.upperLog.captureLost == 1u, "W5.8 finding 7: the dead primary contact is ended, its control told it lost its capture");
    Require(scene.host.GetCapturedControl() == scene.lower && DxUi::PointerContactAccess::TrackedContacts(scene.host) == 1u, "and the new press is primary");

    // Windows reuses id 2 for a new press while the host still holds the old one as pressed.
    fake.Touch(2u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 2u), "a press arrives for an id still pressed here");
    Require(scene.lowerLog.captureLost == 1u && scene.lowerLog.down == 1u, "W5.8 finding 7: the old contact ends as a capture loss");
    Require(scene.upperLog.down == 2u && scene.host.GetCapturedControl() == scene.upper, "and the press starts a fresh contact where it is");
    fake.Touch(2u, POINT{50, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 2u), "it lifts");
    Require(scene.upperLog.up == 1u, "as a click of its own");

    // A pen Windows no longer reports in range rejects no touch.
    fake.Pen(5u, POINT{150, 210}, kPenHover);
    Require(scene.Send(WM_POINTERUPDATE, 5u), "a pen hovers");
    fake.Forget(5u); // its leave never reached the window
    fake.Touch(6u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 6u), "a finger presses");
    Require(scene.upperLog.down == 3u, "W5.8 finding 7: a stale pen rejects no touch");
    fake.Touch(6u, POINT{50, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 6u), "and lifts");
    Require(DxUi::PointerContactAccess::TrackedContacts(scene.host) == 0u, "nothing stale remains");
}

// Review finding 1 and the brief's removal sequence: a control a secondary contact holds is removed from the tree (and
// destroyed) between messages: it is told it lost its capture while still in the tree, and the contact's next messages never
// touch it. A control the primary contact holds that is removed loses the host's capture the same way.
void TestPointerContactsRemovedControlIsToldAndNeverTouched()
{
    ProbeScene scene;
    ContactLog extraLog;
    auto* const extra = scene.Root().AddChild<ContactProbe>(extraLog);
    extra->SetBounds(D2D1::RectF(0.0f, 240.0f, 200.0f, 300.0f));
    FakePointers fake;
    fake.Touch(1u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger presses the upper control");
    fake.Touch(2u, POINT{50, 260}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 2u), "a second finger presses the third control");
    Require(DxUi::PointerContactAccess::ContactCapture(scene.host, 2u) == extra, "which the second contact holds");
    {
        std::unique_ptr<DxUi::Control> taken = scene.Root().TakeChild(2u);
        Require(taken.get() == extra, "the application removes the third control");
        Require(extraLog.captureLost == 1u, "W5.8: a removed control a secondary contact held is told it lost its capture");
    } // and destroys it
    Require(DxUi::PointerContactAccess::ContactCapture(scene.host, 2u) == nullptr, "the contact holds nothing");
    fake.Touch(2u, POINT{60, 260}, kTouchMove);
    Require(scene.Send(WM_POINTERUPDATE, 2u), "the second finger moves");
    fake.Touch(2u, POINT{60, 260}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 2u), "and lifts: nothing is dereferenced (ASan)");

    {
        std::unique_ptr<DxUi::Control> taken = scene.Root().TakeChild(0u);
        Require(taken.get() == scene.upper && scene.upperLog.captureLost == 1u, "the primary contact's control is removed and told");
    }
    scene.upper = nullptr;
    fake.Touch(1u, POINT{60, 50}, kTouchMove);
    Require(scene.Send(WM_POINTERUPDATE, 1u), "the first finger moves");
    fake.Touch(1u, POINT{60, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 1u), "and lifts: nothing is dereferenced (ASan)");
    Require(DxUi::PointerContactAccess::TrackedContacts(scene.host) == 0u && scene.host.GetCapturedControl() == nullptr, "nothing is held");
}

// Review finding 8: a contact's button is decided at its press (the pen's barrel button) and kept for its moves and its
// release, and the keys a control reads are built the same way for a primary and a secondary contact.
void TestPointerContactsButtonIsDecidedAtThePress()
{
    ProbeScene scene;
    FakePointers fake;
    // Primary pen with its barrel pressed, released before the lift.
    fake.Pen(4u, POINT{50, 50}, kPenDown, 300u, 0, 0, PEN_FLAG_BARREL);
    Require(scene.Send(WM_POINTERDOWN, 4u), "a pen presses with its barrel button");
    fake.Pen(4u, POINT{52, 50}, kPenMove, 300u);
    Require(scene.Send(WM_POINTERUPDATE, 4u), "moves with the barrel released");
    fake.Pen(4u, POINT{52, 50}, kPenUp);
    Require(scene.Send(WM_POINTERUP, 4u), "and lifts");
    const UINT primaryDown = scene.upperLog.downModifiers;
    const UINT primaryMove = scene.upperLog.moveModifiers;
    Require(scene.upperLog.rightDown == 1u && scene.upperLog.rightUp == 1u && scene.upperLog.up == 0u,
            "the primary pen's press and release are the secondary button");
    Require((primaryMove & MK_RBUTTON) != 0u && (primaryMove & MK_LBUTTON) == 0u, "and its moves carry that button");
    fake.Pen(4u, POINT{52, 50}, kPenLeave);
    Require(scene.Send(WM_POINTERLEAVE, 4u), "the pen leaves range");

    // The same strokes as a secondary contact, while a finger holds the upper control.
    fake.Touch(1u, POINT{50, 20}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger presses the upper control");
    fake.Pen(4u, POINT{50, 150}, kPenDown, 300u, 0, 0, PEN_FLAG_BARREL);
    Require(scene.Send(WM_POINTERDOWN, 4u), "the pen presses the lower control with its barrel button");
    fake.Pen(4u, POINT{52, 150}, kPenMove, 300u);
    Require(scene.Send(WM_POINTERUPDATE, 4u), "moves with the barrel released");
    fake.Pen(4u, POINT{52, 150}, kPenUp);
    Require(scene.Send(WM_POINTERUP, 4u), "and lifts");
    Require(scene.lowerLog.rightDown == 1u && scene.lowerLog.rightUp == 1u && scene.lowerLog.up == 0u,
            "W5.8 finding 8: a secondary pen's release keeps the button of its press");
    Require(scene.lowerLog.moveModifiers == primaryMove && scene.lowerLog.downModifiers == primaryDown,
            "W5.8 finding 8: a secondary contact's keys are built as a primary contact's");
}

// The mouse and a touch at once: the mouse keeps the host's capture and its own gesture, the touch keeps its own slot, a touch
// on the control the mouse holds is consumed (one control, one pointer), and each release ends only its own gesture.
void TestPointerContactsMouseAndTouchAtOnce()
{
    ProbeScene scene;
    FakePointers fake;
    Require(scene.SendOther(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(50, 50)), "the mouse presses the upper control");
    fake.Touch(1u, POINT{50, 150}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger presses the lower control");
    fake.Touch(2u, POINT{60, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 2u), "another finger presses the control the mouse holds");
    Require(scene.upperLog.down == 1u, "which takes no second gesture");
    Require(scene.SendOther(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(80, 60)), "the mouse drags");
    fake.Touch(1u, POINT{70, 160}, kTouchMove);
    Require(scene.Send(WM_POINTERUPDATE, 1u), "the finger drags");
    Require(scene.upperLog.move == 1u && scene.lowerLog.move == 1u, "each drag reaches only its own control");
    Require(scene.upperLog.lastDetails.device == DxUi::PointerDevice::Mouse && scene.lowerLog.lastDetails.id == 1u, "each with its own pointer");
    Require(scene.SendOther(WM_LBUTTONUP, 0u, MAKELPARAM(80, 60)), "the mouse releases");
    Require(scene.upperLog.up == 1u && scene.host.GetCapturedControl() == nullptr, "ending the mouse's gesture");
    Require(DxUi::PointerContactAccess::ContactCapture(scene.host, 1u) == scene.lower, "while the finger keeps its own");
    fake.Touch(1u, POINT{70, 160}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 1u), "the finger lifts");
    fake.Touch(2u, POINT{60, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 2u), "and the consumed finger too");
    Require(scene.lowerLog.up == 1u && scene.upperLog.up == 1u && DxUi::PointerContactAccess::TrackedContacts(scene.host) == 0u, "each release ended its own");
}

// Controls asked about capture outside a pointer event (a key, a hover change) see a touch contact's slot: Escape on a Slider
// a secondary contact drags ends that contact's capture and leaves the primary gesture alone, and a mouse leave never ends a
// Button press a contact holds.
void TestPointerContactsControlsSeeContactCapturesOutsideAPointerEvent()
{
    DxUi::WindowHost host;
    auto theme          = DxUi::MakeDefaultThemePalette(false);
    theme.reducedMotion = true;
    host.SetTheme(theme);
    auto root     = std::make_unique<DxUi::Panel>();
    auto* first   = root->AddChild<DxUi::Slider>();
    auto* second  = root->AddChild<DxUi::Slider>();
    auto* button  = root->AddChild<DxUi::Button>(L"Go");
    size_t clicks = 0u;
    first->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 48.0f));
    second->SetBounds(D2D1::RectF(0.0f, 80.0f, 220.0f, 128.0f));
    button->SetBounds(D2D1::RectF(0.0f, 160.0f, 120.0f, 200.0f));
    button->SetOnClick([&clicks] { ++clicks; });
    first->SetValue(50.0);
    second->SetValue(50.0);
    host.SetRoot(std::move(root));
    host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 220.0f));
    const auto centre = [](const D2D1_RECT_F& rect)
    { return POINT{static_cast<LONG>((rect.left + rect.right) * 0.5f), static_cast<LONG>((rect.top + rect.bottom) * 0.5f)}; };
    const auto send = [&host](UINT message, UINT32 id)
    {
        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, message, MAKEWPARAM(static_cast<WORD>(id), 0u), 0, handled));
        return handled;
    };
    FakePointers fake;
    fake.Touch(1u, centre(first->DebugGetThumbRect()), kTouchDown);
    Require(send(WM_POINTERDOWN, 1u), "a finger grabs the first Slider");
    fake.Touch(2u, centre(second->DebugGetThumbRect()), kTouchDown);
    Require(send(WM_POINTERDOWN, 2u), "another grabs the second");
    host.SetFocusControl(second, false);
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_KEYDOWN, VK_ESCAPE, 1, handled));
    Require(DxUi::PointerContactAccess::ContactCapture(host, 2u) == nullptr, "Escape on the second Slider ends its contact's capture");
    Require(host.GetCapturedControl() == first, "and leaves the first contact's gesture alone");
    fake.Touch(1u, centre(first->DebugGetThumbRect()), kTouchUp);
    Require(send(WM_POINTERUP, 1u), "the first finger lifts");
    fake.Touch(2u, centre(second->DebugGetThumbRect()), kTouchUp);
    Require(send(WM_POINTERUP, 2u), "the second finger lifts");

    // A Button pressed by a secondary contact keeps its press when the mouse's hover leaves it.
    fake.Touch(3u, POINT{10, 10}, kTouchDown);
    Require(send(WM_POINTERDOWN, 3u), "a finger presses the first Slider's track");
    fake.Touch(4u, centre(button->GetBounds()), kTouchDown);
    Require(send(WM_POINTERDOWN, 4u), "another presses the Button");
    Require(DxUi::PointerContactAccess::ContactCapture(host, 4u) == button, "which that contact holds");
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0u, MAKELPARAM(60, 180), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSELEAVE, 0u, 0, handled));
    fake.Touch(4u, centre(button->GetBounds()), kTouchUp);
    Require(send(WM_POINTERUP, 4u), "the finger on the Button lifts");
    Require(clicks == 1u, "the Button clicks: the mouse's leave did not end the contact's press");
    fake.Touch(3u, POINT{10, 10}, kTouchUp);
    Require(send(WM_POINTERUP, 3u), "the other finger lifts");
}

// The contacts on a real non-activating window: pointer points go through ScreenToClient, the primary contact's capture
// through SetCapture and ReleaseCapture, and the host's own release (WM_CAPTURECHANGED naming no window) re-enters without
// ending a secondary contact. Another window taking the capture, WM_CANCELMODE and deactivation end every contact, each
// control told once. Every message is sent to the test's own window.
void TestPointerContactsOnANonActivatingWindow()
{
    WindowProbeScene scene;
    const HWND hwnd = scene.window.Hwnd();
    auto& host      = scene.window.Host();
    FakePointers fake;
    fake.Touch(1u, scene.Screen(30.0f, 20.0f), kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u) == 0, "the window handles the first finger's press");
    Require(scene.upperLog.down == 1u, "which reaches the upper control");
    RequireFloatNear(scene.upperLog.lastPoint.x, 30.0f, 0.75f, "at its client point (ScreenToClient)");
    RequireFloatNear(scene.upperLog.lastPoint.y, 20.0f, 0.75f, "both ways");
    Require(GetCapture() == hwnd, "the primary contact's capture is the window's mouse capture");
    fake.Touch(2u, scene.Screen(30.0f, 100.0f), kTouchDown);
    static_cast<void>(scene.Send(WM_POINTERDOWN, 2u));
    Require(DxUi::PointerContactAccess::ContactCapture(host, 2u) == scene.lower && GetCapture() == hwnd, "the second finger holds a slot of its own");
    fake.Touch(1u, scene.Screen(30.0f, 20.0f), kTouchUp);
    static_cast<void>(scene.Send(WM_POINTERUP, 1u));
    Require(scene.upperLog.up == 1u && GetCapture() != hwnd, "the first finger's release releases the window's capture");
    Require(DxUi::PointerContactAccess::ContactCapture(host, 2u) == scene.lower && scene.lowerLog.captureLost == 0u,
            "the host's own release (WM_CAPTURECHANGED re-entry) leaves the second finger's gesture alone");
    fake.Touch(2u, scene.Screen(40.0f, 100.0f), kTouchMove);
    static_cast<void>(scene.Send(WM_POINTERUPDATE, 2u));
    Require(scene.lowerLog.move == 1u, "which drags on");

    // Another window takes the capture.
    static_cast<void>(SendMessageW(hwnd, WM_CAPTURECHANGED, 0u, reinterpret_cast<LPARAM>(GetDesktopWindow())));
    Require(scene.lowerLog.captureLost == 1u && DxUi::PointerContactAccess::TrackedContacts(host) == 0u,
            "a capture taken by another window ends every contact");

    // Deactivation.
    fake.Touch(3u, scene.Screen(30.0f, 20.0f), kTouchDown);
    static_cast<void>(scene.Send(WM_POINTERDOWN, 3u));
    fake.Touch(4u, scene.Screen(30.0f, 100.0f), kTouchDown);
    static_cast<void>(scene.Send(WM_POINTERDOWN, 4u));
    static_cast<void>(SendMessageW(hwnd, WM_ACTIVATE, WA_INACTIVE, 0));
    Require(scene.upperLog.captureLost == 1u && scene.lowerLog.captureLost == 2u && DxUi::PointerContactAccess::TrackedContacts(host) == 0u,
            "deactivation ends every contact, each control told once");
    Require(host.GetCapturedControl() == nullptr && GetCapture() != hwnd, "and the window holds no capture");

    // WM_CANCELMODE.
    fake.Touch(5u, scene.Screen(30.0f, 20.0f), kTouchDown);
    static_cast<void>(scene.Send(WM_POINTERDOWN, 5u));
    fake.Touch(6u, scene.Screen(30.0f, 100.0f), kTouchDown);
    static_cast<void>(scene.Send(WM_POINTERDOWN, 6u));
    static_cast<void>(SendMessageW(hwnd, WM_CANCELMODE, 0u, 0));
    Require(scene.upperLog.captureLost == 2u && scene.lowerLog.captureLost == 3u && DxUi::PointerContactAccess::TrackedContacts(host) == 0u,
            "WM_CANCELMODE ends every contact, each control told once");
    fake.Touch(5u, scene.Screen(30.0f, 20.0f), kTouchUp);
    static_cast<void>(scene.Send(WM_POINTERUP, 5u));
    fake.Touch(6u, scene.Screen(30.0f, 100.0f), kTouchUp);
    static_cast<void>(scene.Send(WM_POINTERUP, 6u));
    Require(scene.upperLog.up == 1u && scene.lowerLog.up == 0u, "their releases click nothing");
}

namespace
{
struct RaisedEvents final
{
    std::vector<std::wstring> events;
    static void Record(const DxUi::AccessibilityRaisedEventForTest& event, void* context) noexcept
    {
        try
        {
            static_cast<RaisedEvents*>(context)->events.push_back(
                std::format(L"{} {} {} {} -> {}", static_cast<int>(event.kind), event.id, event.sender, event.oldValue, event.newValue));
        }
        catch (const std::bad_alloc&)
        {
            DxUi::Failure::FailAllocation();
        }
        catch (const std::exception&)
        {
            DxUi::Failure::FailUnexpected();
        }
    }
};
} // namespace

// Gate clause "UI Automation unchanged": with an in-process client listening, a touch press on a Button and a touch drag on
// a Slider raise exactly the UI Automation events (kind, id, sender, old and new values, focus included) that the same mouse
// press and drag raise.
void TestPointerContactsTouchAndMouseRaiseTheSameAutomationEvents()
{
    const auto previousListening = DxUi::DebugGetAccessibilitySystemListenersForTest();
    const auto restoreListening  = wil::scope_exit([&] { DxUi::DebugSetAccessibilitySystemListenersForTest(previousListening); });
    DxUi::DebugSetAccessibilitySystemListenersForTest(true);
    AttachedHostWindow window;
    auto& host          = window.Host();
    auto theme          = host.GetTheme();
    theme.reducedMotion = true;
    host.SetTheme(theme);
    auto root     = std::make_unique<DxUi::Panel>();
    auto* button  = root->AddChild<DxUi::Button>(L"Go");
    auto* slider  = root->AddChild<DxUi::Slider>();
    size_t clicks = 0u;
    button->SetBounds(D2D1::RectF(8.0f, 8.0f, 108.0f, 40.0f));
    button->SetOnClick([&clicks] { ++clicks; });
    slider->SetBounds(D2D1::RectF(8.0f, 60.0f, 228.0f, 108.0f));
    slider->SetAccessibleName(L"Level");
    slider->SetValue(50.0);
    host.SetRoot(std::move(root));
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages();
    UiaTest::Subscription subscription;
    subscription.properties       = {UIA_RangeValueValuePropertyId, UIA_HasKeyboardFocusPropertyId};
    subscription.automationEvents = {UIA_Invoke_InvokedEventId};
    UiaTest::Client client(window.Hwnd(), subscription, [&window] { window.PumpMessages(); });
    static_cast<void>(client.Root());
    static_cast<void>(client.WaitOutTheStream());
    RaisedEvents raised;
    DxUi::DebugSetAccessibilityEventRecorderForTest(&RaisedEvents::Record, &raised);
    const auto clearRecorder = wil::scope_exit([] { DxUi::DebugSetAccessibilityEventRecorderForTest(nullptr, nullptr); });
    const auto settle        = [&]
    {
        window.PumpMessages();
        static_cast<void>(client.WaitOutTheStream());
        window.PumpMessages();
    };
    const auto clientLp = [&](float xDip, float yDip)
    { return MAKELPARAM(static_cast<short>(std::lround(host.DipsToPixels(xDip))), static_cast<short>(std::lround(host.DipsToPixels(yDip)))); };
    const auto screen = [&](float xDip, float yDip)
    {
        POINT point{static_cast<LONG>(std::lround(host.DipsToPixels(xDip))), static_cast<LONG>(std::lround(host.DipsToPixels(yDip)))};
        static_cast<void>(ClientToScreen(window.Hwnd(), &point));
        return point;
    };
    const auto reset = [&]
    {
        host.SetFocusControl(nullptr, false);
        slider->SetValue(50.0);
        settle();
        raised.events.clear();
    };
    const D2D1_RECT_F thumb = slider->DebugGetThumbRect();
    const float grabX       = (thumb.left + thumb.right) * 0.5f;
    const float grabY       = (thumb.top + thumb.bottom) * 0.5f;

    // The mouse.
    reset();
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, clientLp(40.0f, 20.0f)));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONUP, 0u, clientLp(40.0f, 20.0f)));
    settle();
    const std::vector<std::wstring> mouseButton = raised.events;
    reset();
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, clientLp(grabX, grabY)));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_MOUSEMOVE, MK_LBUTTON, clientLp(200.0f, grabY)));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONUP, 0u, clientLp(200.0f, grabY)));
    settle();
    const std::vector<std::wstring> mouseSlider = raised.events;
    const double mouseValue                     = slider->GetValue();

    // The same with a touch contact.
    FakePointers fake;
    const auto send = [&](UINT message, UINT32 id)
    { static_cast<void>(DeliverPointerMessageForTest(window.Hwnd(), message, MAKEWPARAM(static_cast<WORD>(id), 0u), 0)); };
    reset();
    fake.Touch(1u, screen(40.0f, 20.0f), kTouchDown);
    send(WM_POINTERDOWN, 1u);
    fake.Touch(1u, screen(40.0f, 20.0f), kTouchUp);
    send(WM_POINTERUP, 1u);
    settle();
    const std::vector<std::wstring> touchButton = raised.events;
    reset();
    fake.Touch(2u, screen(grabX, grabY), kTouchDown);
    send(WM_POINTERDOWN, 2u);
    fake.Touch(2u, screen(200.0f, grabY), kTouchMove);
    send(WM_POINTERUPDATE, 2u);
    fake.Touch(2u, screen(200.0f, grabY), kTouchUp);
    send(WM_POINTERUP, 2u);
    settle();
    const std::vector<std::wstring> touchSlider = raised.events;

    std::cout << "    [W5.8] UIA events: mouse button " << mouseButton.size() << ", touch button " << touchButton.size() << ", mouse slider "
              << mouseSlider.size() << ", touch slider " << touchSlider.size() << '\n';
    Require(clicks == 2u, "both presses clicked the Button");
    Require(slider->GetValue() == mouseValue && mouseValue > 80.0, "both drags set the same value");
    Require(! mouseSlider.empty(), "the mouse drag raised UI Automation events");
    Require(touchButton == mouseButton, "W5.8 gate: a touch press on the Button raises the mouse press's UI Automation events");
    Require(touchSlider == mouseSlider, "W5.8 gate: a touch drag on the Slider raises the mouse drag's UI Automation events");
}

namespace
{
// A non-activating test window with a probe above a ScrollPanel that holds two probes (review 2): pointer messages carry
// screen points, mouse messages client pixels.
class WindowScrollScene final
{
public:
    WindowScrollScene()
    {
        auto& host          = window.Host();
        auto theme          = host.GetTheme();
        theme.reducedMotion = true;
        host.SetTheme(theme);
        auto root = std::make_unique<DxUi::Panel>();
        upper     = root->AddChild<ContactProbe>(upperLog);
        upper->SetBounds(D2D1::RectF(0.0f, 0.0f, 120.0f, 60.0f));
        scroll = root->AddChild<DxUi::ScrollPanel>();
        scroll->SetBounds(D2D1::RectF(0.0f, 80.0f, 200.0f, 200.0f));
        first = scroll->AddChild<ContactProbe>(firstLog);
        first->SetBounds(D2D1::RectF(10.0f, 90.0f, 110.0f, 130.0f));
        second = scroll->AddChild<ContactProbe>(secondLog);
        second->SetBounds(D2D1::RectF(10.0f, 140.0f, 110.0f, 180.0f));
        host.SetRoot(std::move(root));
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        window.PumpMessages();
    }
    [[nodiscard]] POINT Screen(float xDip, float yDip)
    {
        POINT point{static_cast<LONG>(std::lround(window.Host().DipsToPixels(xDip))), static_cast<LONG>(std::lround(window.Host().DipsToPixels(yDip)))};
        static_cast<void>(ClientToScreen(window.Hwnd(), &point));
        return point;
    }
    LRESULT Send(UINT message, UINT32 id)
    {
        return DeliverPointerMessageForTest(window.Hwnd(), message, MAKEWPARAM(static_cast<WORD>(id), 0u), 0);
    }
    LRESULT Mouse(UINT message, WPARAM keys, float xDip, float yDip)
    {
        auto& host = window.Host();
        return SendMessageW(window.Hwnd(),
                            message,
                            keys,
                            MAKELPARAM(static_cast<short>(std::lround(host.DipsToPixels(xDip))), static_cast<short>(std::lround(host.DipsToPixels(yDip)))));
    }

    AttachedHostWindow window;
    ContactLog upperLog;
    ContactLog firstLog;
    ContactLog secondLog;
    ContactProbe* upper       = nullptr;
    DxUi::ScrollPanel* scroll = nullptr;
    ContactProbe* first       = nullptr;
    ContactProbe* second      = nullptr;
};

// A host without a window holding a Slider and a probe (review 2).
class SliderScene final
{
public:
    SliderScene()
    {
        auto theme          = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion = true;
        host.SetTheme(theme);
        auto root = std::make_unique<DxUi::Panel>();
        probe     = root->AddChild<ContactProbe>(probeLog);
        probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 60.0f));
        slider = root->AddChild<DxUi::Slider>();
        slider->SetBounds(D2D1::RectF(0.0f, 80.0f, 220.0f, 128.0f));
        slider->SetValue(50.0);
        host.SetRoot(std::move(root));
        host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 140.0f));
    }
    bool Send(UINT message, UINT32 id)
    {
        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, message, MAKEWPARAM(static_cast<WORD>(id), 0u), 0, handled));
        return handled;
    }
    bool SendOther(UINT message, WPARAM wParam, LPARAM lParam)
    {
        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, message, wParam, lParam, handled));
        return handled;
    }
    [[nodiscard]] POINT ThumbCentre() const
    {
        const D2D1_RECT_F thumb = slider->DebugGetThumbRect();
        return POINT{static_cast<LONG>((thumb.left + thumb.right) * 0.5f), static_cast<LONG>((thumb.top + thumb.bottom) * 0.5f)};
    }

    DxUi::WindowHost host;
    ContactLog probeLog;
    ContactProbe* probe  = nullptr;
    DxUi::Slider* slider = nullptr;
};
} // namespace

// Review 2, findings 1 and 7: a press handler whose nested loop saw its own contact lift (a context menu's loop) leaves no
// capture behind: the press asks whether the contact it dispatches is still tracked and pressed. For a touch, for a pen with
// its barrel button, and for a pen that pressed again inside the loop (a new press of the same id: a new generation), whose
// new press keeps the capture it took.
void TestPointerContactsPressThatLiftedInANestedLoopTakesNoCapture()
{
    {
        WindowProbeScene scene;
        const HWND hwnd = scene.window.Hwnd();
        auto& host      = scene.window.Host();
        FakePointers fake;
        scene.upperLog.onDown = [&](DxUi::ControlHost&)
        {
            fake.Touch(1u, scene.Screen(30.0f, 20.0f), kTouchUp);
            static_cast<void>(scene.Send(WM_POINTERUP, 1u));
        };
        fake.Touch(1u, scene.Screen(30.0f, 20.0f), kTouchDown);
        static_cast<void>(scene.Send(WM_POINTERDOWN, 1u));
        scene.upperLog.onDown = nullptr;
        Require(scene.upperLog.down == 1u && scene.upperLog.up == 1u,
                std::format("a finger presses and lifts inside its press handler's loop (down {}, up {}, double {})",
                            scene.upperLog.down,
                            scene.upperLog.up,
                            scene.upperLog.doubleClick)
                    .c_str());
        Require(host.GetCapturedControl() == nullptr && GetCapture() != hwnd,
                "W5.8 review 2 finding 1: the press of a contact that lifted in a nested loop takes no capture and no SetCapture");
        Require(DxUi::PointerContactAccess::TrackedContacts(host) == 0u, "and nothing is tracked");
    }
    {
        WindowProbeScene scene;
        const HWND hwnd = scene.window.Hwnd();
        auto& host      = scene.window.Host();
        FakePointers fake;
        scene.upperLog.onDown = [&](DxUi::ControlHost&)
        {
            fake.Pen(4u, scene.Screen(30.0f, 20.0f), kPenUp, 0u, 0, 0, PEN_FLAG_BARREL);
            static_cast<void>(scene.Send(WM_POINTERUP, 4u));
        };
        fake.Pen(4u, scene.Screen(30.0f, 20.0f), kPenDown, 300u, 0, 0, PEN_FLAG_BARREL);
        static_cast<void>(scene.Send(WM_POINTERDOWN, 4u));
        scene.upperLog.onDown = nullptr;
        Require(scene.upperLog.rightDown == 1u && scene.upperLog.rightUp == 1u, "a pen presses with its barrel button and lifts inside the loop");
        Require(host.GetCapturedControl() == nullptr && GetCapture() != hwnd, "W5.8 review 2 finding 1: a lifted pen's press takes no capture");
        fake.Pen(4u, scene.Screen(30.0f, 20.0f), kPenLeave);
        static_cast<void>(scene.Send(WM_POINTERLEAVE, 4u));
    }
    {
        WindowProbeScene scene;
        const HWND hwnd = scene.window.Hwnd();
        auto& host      = scene.window.Host();
        FakePointers fake;
        scene.upperLog.onDown = [&](DxUi::ControlHost&)
        {
            scene.upperLog.onDown = nullptr;
            fake.Pen(4u, scene.Screen(30.0f, 20.0f), kPenUp);
            static_cast<void>(scene.Send(WM_POINTERUP, 4u));
            fake.Pen(4u, scene.Screen(30.0f, 100.0f), kPenDown, 300u);
            static_cast<void>(scene.Send(WM_POINTERDOWN, 4u));
        };
        fake.Pen(4u, scene.Screen(30.0f, 20.0f), kPenDown, 300u);
        static_cast<void>(scene.Send(WM_POINTERDOWN, 4u));
        Require(scene.lowerLog.down == 1u, "the pen lifts and presses the lower control inside the loop");
        Require(host.GetCapturedControl() == scene.lower && scene.lowerLog.captureLost == 0u && GetCapture() == hwnd,
                "W5.8 review 2 findings 1 and 7: the earlier press takes nothing from the pen's new press");
        fake.Pen(4u, scene.Screen(30.0f, 100.0f), kPenUp);
        static_cast<void>(scene.Send(WM_POINTERUP, 4u));
        Require(scene.lowerLog.up == 1u && host.GetCapturedControl() == nullptr && GetCapture() != hwnd, "the new press ends as its own click");
        fake.Pen(4u, scene.Screen(30.0f, 100.0f), kPenLeave);
        static_cast<void>(scene.Send(WM_POINTERLEAVE, 4u));
    }
}

// Review 2, finding 8: a secondary pen's barrel press on a ScrollPanel child takes the forwarded gesture (no GetKeyState for a
// contact): the pen's move outside the child and its release still reach that child.
void TestPointerContactsSecondaryPenBarrelPressThroughAScrollPanel()
{
    WindowScrollScene scene;
    auto& host = scene.window.Host();
    FakePointers fake;
    fake.Touch(1u, scene.Screen(30.0f, 20.0f), kTouchDown);
    static_cast<void>(scene.Send(WM_POINTERDOWN, 1u));
    Require(host.GetCapturedControl() == scene.upper, "a finger holds the upper control");
    fake.Pen(4u, scene.Screen(30.0f, 100.0f), kPenDown, 300u, 0, 0, PEN_FLAG_BARREL);
    static_cast<void>(scene.Send(WM_POINTERDOWN, 4u));
    Require(scene.firstLog.rightDown == 1u && DxUi::PointerContactAccess::ContactCapture(host, 4u) == scene.scroll,
            "a secondary pen presses a ScrollPanel child with its barrel button");
    fake.Pen(4u, scene.Screen(160.0f, 190.0f), kPenMove, 300u, 0, 0, PEN_FLAG_BARREL);
    static_cast<void>(scene.Send(WM_POINTERUPDATE, 4u));
    Require(scene.firstLog.move == 1u && scene.secondLog.move == 0u,
            "W5.8 review 2 finding 8: the panel forwards the pen's move outside the child to the child that took the press");
    fake.Pen(4u, scene.Screen(160.0f, 190.0f), kPenUp, 0u, 0, 0, PEN_FLAG_BARREL);
    static_cast<void>(scene.Send(WM_POINTERUP, 4u));
    Require(scene.firstLog.rightUp == 1u, "and its release");
    fake.Touch(1u, scene.Screen(30.0f, 20.0f), kTouchUp);
    static_cast<void>(scene.Send(WM_POINTERUP, 1u));
    fake.Pen(4u, scene.Screen(160.0f, 190.0f), kPenLeave);
    static_cast<void>(scene.Send(WM_POINTERLEAVE, 4u));
}

// Review 2, finding 3: the long press is refused when the pressed control declares its press a held gesture. A finger that
// sets a Slider at the press (on its track) and holds still past the hold time lifts as an ordinary release: the Slider keeps
// the value, and is not told it lost its capture. A probe held the same way still gets the long press.
void TestPointerContactsHeldGestureRefusesTheLongPress()
{
    SliderScene scene;
    FakePointers fake;
    size_t cancels = 0u;
    scene.slider->SetOnChange([&cancels](DxUi::SliderChange change)
    {
        if (change.phase == DxUi::SliderChangePhase::Cancel)
            ++cancels;
    });
    const LONG y = scene.ThumbCentre().y;
    fake.SetTimeMs(5000u);
    fake.Touch(1u, POINT{200, y}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger presses the Slider's track");
    const double set = scene.slider->GetValue();
    Require(set > 80.0, "which sets the Slider at the press");
    fake.SetTimeMs(5000u + 1500u);
    fake.Touch(1u, POINT{200, y + 1}, kTouchMove);
    Require(scene.Send(WM_POINTERUPDATE, 1u), "the finger holds still past the hold time");
    fake.Touch(1u, POINT{200, y + 1}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 1u), "and lifts");
    Require(scene.slider->GetValue() == set, "W5.8 review 2 finding 3: a held Slider press lifts as an ordinary release and keeps its value");
    Require(cancels == 0u, "W5.8 review 3: the held track press is never canceled (no capture loss)");
    Require(scene.host.GetCapturedControl() == nullptr && DxUi::PointerContactAccess::TrackedContacts(scene.host) == 0u, "nothing is held after it");

    // The thumb, grabbed off its centre, held and lifted: no capture loss (the value alone cannot tell, as a capture loss
    // restores the value the press kept).
    const D2D1_RECT_F thumbRect = scene.slider->DebugGetThumbRect();
    const POINT thumb{static_cast<LONG>(thumbRect.left + 2.0f), static_cast<LONG>((thumbRect.top + thumbRect.bottom) * 0.5f)};
    fake.SetTimeMs(10000u);
    fake.Touch(2u, thumb, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 2u), "a finger grabs the thumb off its centre");
    fake.SetTimeMs(10000u + 1500u);
    fake.Touch(2u, thumb, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 2u), "and lifts after the hold time");
    Require(cancels == 0u, "W5.8 review 3: a held thumb is never canceled by a long press");

    // The probe declares nothing: it gets the long press.
    fake.SetTimeMs(20000u);
    fake.Touch(3u, POINT{50, 30}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 3u), "a finger presses the probe");
    fake.SetTimeMs(20000u + 1500u);
    fake.Touch(3u, POINT{50, 30}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 3u), "and lifts after the hold time");
    Require(scene.probeLog.rightDown == 1u && scene.probeLog.rightUp == 1u && scene.probeLog.up == 0u,
            "a control that declares no held gesture gets the long press");
}

// A long press on a real non-activating window: the contact's own press ends as a capture loss, the secondary-button click
// follows at the press point, and the window holds no capture afterwards.
void TestPointerContactsLongPressOnANonActivatingWindow()
{
    WindowProbeScene scene;
    const HWND hwnd = scene.window.Hwnd();
    auto& host      = scene.window.Host();
    FakePointers fake;
    fake.SetTimeMs(3000u);
    fake.Touch(1u, scene.Screen(30.0f, 20.0f), kTouchDown);
    static_cast<void>(scene.Send(WM_POINTERDOWN, 1u));
    Require(GetCapture() == hwnd && host.GetCapturedControl() == scene.upper, "a finger presses the upper control and the window captures");
    fake.SetTimeMs(3000u + 1500u);
    fake.Touch(1u, scene.Screen(31.0f, 20.0f), kTouchUp);
    static_cast<void>(scene.Send(WM_POINTERUP, 1u));
    Require(scene.upperLog.captureLost == 1u && scene.upperLog.up == 0u, "the long press cancels the contact's own press");
    Require(scene.upperLog.rightDown == 1u && scene.upperLog.rightUp == 1u, "and clicks the secondary button");
    RequireFloatNear(scene.upperLog.lastPoint.x, 30.0f, 0.75f, "at the press point");
    Require(host.GetCapturedControl() == nullptr && GetCapture() != hwnd && DxUi::PointerContactAccess::TrackedContacts(host) == 0u,
            "the window holds no capture after it");
}

// Review 2, findings 4 and 5: one control serves one pointer at a time. A mouse press, its moves and its release on a control
// a contact's slot holds are consumed (no second gesture, no click), and so is a new primary contact's press there; a mouse
// hover over a Slider a contact drags never drives it.
void TestPointerContactsMouseOnAControlATouchHolds()
{
    ProbeScene scene;
    FakePointers fake;
    fake.Touch(1u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a first finger presses the upper control");
    fake.Touch(2u, POINT{50, 150}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 2u), "a second finger presses the lower control");
    fake.Touch(1u, POINT{50, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 1u), "the first finger lifts");
    Require(DxUi::PointerContactAccess::ContactCapture(scene.host, 2u) == scene.lower && scene.host.GetCapturedControl() == nullptr,
            "the second finger holds the lower control's slot");
    static_cast<void>(scene.SendOther(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(60, 160)));
    static_cast<void>(scene.SendOther(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(70, 160)));
    static_cast<void>(scene.SendOther(WM_LBUTTONUP, 0u, MAKELPARAM(70, 160)));
    static_cast<void>(scene.SendOther(WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELPARAM(70, 160)));
    static_cast<void>(scene.SendOther(WM_LBUTTONUP, 0u, MAKELPARAM(70, 160)));
    Require(scene.lowerLog.down == 1u && scene.lowerLog.up == 0u && scene.lowerLog.move == 0u,
            "W5.8 review 2 finding 4: the mouse's press, move, release and double click on the held control are consumed");
    Require(scene.host.GetCapturedControl() == nullptr && DxUi::PointerContactAccess::ContactCapture(scene.host, 2u) == scene.lower,
            "the mouse takes no capture, and the finger keeps its gesture");
    fake.Touch(3u, POINT{60, 170}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 3u), "a new primary finger presses the held control");
    fake.Touch(3u, POINT{60, 170}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 3u), "and lifts");
    Require(scene.lowerLog.down == 1u && scene.lowerLog.up == 0u, "W5.8 review 2 finding 4: it is consumed too");
    fake.Touch(2u, POINT{50, 150}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 2u), "the second finger lifts");
    Require(scene.lowerLog.up == 1u && scene.lowerLog.lastDetails.id == 2u, "as its own click");

    // A mouse hover over a Slider a secondary contact drags.
    SliderScene sliders;
    const POINT grab = sliders.ThumbCentre();
    fake.Touch(5u, POINT{50, 30}, kTouchDown);
    Require(sliders.Send(WM_POINTERDOWN, 5u), "a finger presses the probe");
    fake.Touch(6u, grab, kTouchDown);
    Require(sliders.Send(WM_POINTERDOWN, 6u), "another grabs the Slider's thumb");
    fake.Touch(5u, POINT{50, 30}, kTouchUp);
    Require(sliders.Send(WM_POINTERUP, 5u), "the first finger lifts");
    const double held = sliders.slider->GetValue();
    static_cast<void>(sliders.SendOther(WM_MOUSEMOVE, 0u, MAKELPARAM(200, grab.y)));
    Require(sliders.slider->GetValue() == held, "W5.8 review 2 finding 5: a mouse hover over the Slider the finger drags never drives it");
    fake.Touch(6u, POINT{20, grab.y}, kTouchMove);
    Require(sliders.Send(WM_POINTERUPDATE, 6u), "the finger drags");
    Require(sliders.slider->GetValue() < held, "and only the finger moves it");
    fake.Touch(6u, POINT{20, grab.y}, kTouchUp);
    Require(sliders.Send(WM_POINTERUP, 6u), "and lifts");
}

// Review 2, findings 4 and 5 through a ScrollPanel: the panel serves one pointer at a time. While a finger's gesture goes
// through it to one child, a mouse press on its other child is consumed and ends nothing, and a mouse hover over the panel
// drives neither child; the finger's moves and release still reach its child.
void TestPointerContactsScrollPanelUnderTwoPointers()
{
    WindowScrollScene scene;
    auto& host = scene.window.Host();
    FakePointers fake;
    fake.Touch(1u, scene.Screen(30.0f, 20.0f), kTouchDown);
    static_cast<void>(scene.Send(WM_POINTERDOWN, 1u));
    fake.Touch(2u, scene.Screen(30.0f, 100.0f), kTouchDown);
    static_cast<void>(scene.Send(WM_POINTERDOWN, 2u));
    fake.Touch(1u, scene.Screen(30.0f, 20.0f), kTouchUp);
    static_cast<void>(scene.Send(WM_POINTERUP, 1u));
    Require(scene.firstLog.down == 1u && DxUi::PointerContactAccess::ContactCapture(host, 2u) == scene.scroll && host.GetCapturedControl() == nullptr,
            "a secondary finger's gesture goes through the ScrollPanel to its first child");
    static_cast<void>(scene.Mouse(WM_MOUSEMOVE, 0u, 60.0f, 160.0f));
    static_cast<void>(scene.Mouse(WM_LBUTTONDOWN, MK_LBUTTON, 60.0f, 160.0f));
    static_cast<void>(scene.Mouse(WM_MOUSEMOVE, MK_LBUTTON, 70.0f, 165.0f));
    static_cast<void>(scene.Mouse(WM_LBUTTONUP, 0u, 70.0f, 165.0f));
    Require(scene.secondLog.down == 0u && scene.secondLog.up == 0u, "W5.8 review 2 finding 4: the mouse's press on the panel's other child is consumed");
    Require(scene.firstLog.captureLost == 0u && scene.firstLog.move == 0u && scene.secondLog.move == 0u,
            "W5.8 review 2 finding 5: it ends nothing, and the mouse's moves drive neither child");
    Require(host.GetCapturedControl() == nullptr, "the mouse takes no capture");
    fake.Touch(2u, scene.Screen(40.0f, 105.0f), kTouchMove);
    static_cast<void>(scene.Send(WM_POINTERUPDATE, 2u));
    fake.Touch(2u, scene.Screen(40.0f, 105.0f), kTouchUp);
    static_cast<void>(scene.Send(WM_POINTERUP, 2u));
    Require(scene.firstLog.move == 1u && scene.firstLog.up == 1u && scene.firstLog.captureLost == 0u, "the finger's move and release reach its child");
}

// Review 2, finding 9: a contact that ends without a leave (Windows moved its capture) ends the hover it gave.
void TestPointerContactsEndedContactEndsItsHover()
{
    ProbeScene scene;
    FakePointers fake;
    fake.Touch(1u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger presses the upper control");
    fake.Touch(1u, POINT{60, 50}, kTouchMove);
    Require(scene.Send(WM_POINTERUPDATE, 1u), "and drags in it");
    Require(scene.upperLog.hoverEnter == 1u && scene.upperLog.hoverLeave == 0u, "the contact hovers its control");
    Require(scene.Send(WM_POINTERCAPTURECHANGED, 1u), "Windows moves the contact's capture away");
    Require(scene.upperLog.captureLost == 1u, "the contact ends as a capture loss");
    Require(scene.upperLog.hoverLeave == 1u, "W5.8 review 2 finding 9: and the hover it gave ends with it");
}

// Review 2, finding 2: the rest of a contact whose press the host never saw (a DxUi menu's modal loop ate it) is consumed as
// untracked: no press, no move, no hover, no click and no long press.
void TestPointerContactsContactWithoutAPressReachesNoControl()
{
    ProbeScene scene;
    FakePointers fake;
    fake.SetTimeMs(1000u);
    fake.Touch(9u, POINT{50, 50}, kTouchMove);
    Require(scene.Send(WM_POINTERUPDATE, 9u), "the host handles a move of a finger whose press it never saw");
    fake.SetTimeMs(1000u + 2000u);
    fake.Touch(9u, POINT{50, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 9u), "and its lift after the hold time");
    fake.Pen(4u, POINT{50, 150}, kPenMove, 300u);
    Require(scene.Send(WM_POINTERUPDATE, 4u), "and a pen's move in contact whose press it never saw");
    fake.Pen(4u, POINT{50, 150}, kPenUp);
    Require(scene.Send(WM_POINTERUP, 4u), "and its lift");
    Require(scene.upperLog.down == 0u && scene.upperLog.move == 0u && scene.upperLog.up == 0u && scene.upperLog.rightDown == 0u &&
                scene.upperLog.hoverEnter == 0u && scene.lowerLog.down == 0u && scene.lowerLog.move == 0u && scene.lowerLog.up == 0u,
            "W5.8 review 2 finding 2: neither reaches a control: no press, move, hover, click or long press");
    Require(scene.host.GetCapturedControl() == nullptr, "and nothing is held");
}

// Review 3, H1: while a contact pressed as primary holds the host's capture the gesture is that contact's. The mouse's moves,
// presses (left, right, middle, double click) and releases are consumed and reach no control, and the rest of a mouse press
// consumed that way stays consumed after the contact lifts, until the mouse's buttons are up.
void TestPointerContactsMouseNeverDrivesAPrimaryContactsGesture()
{
    SliderScene scene;
    FakePointers fake;
    const POINT grab = scene.ThumbCentre();
    fake.Touch(1u, grab, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger grabs the Slider's thumb");
    Require(scene.host.GetCapturedControl() == scene.slider, "and holds the host's capture");
    const double held = scene.slider->GetValue();
    static_cast<void>(scene.SendOther(WM_MOUSEMOVE, 0u, MAKELPARAM(200, grab.y)));
    Require(scene.slider->GetValue() == held, "W5.8 review 3 H1: a mouse move never drives the finger's drag");
    static_cast<void>(scene.SendOther(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(200, grab.y)));
    static_cast<void>(scene.SendOther(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(210, grab.y)));
    static_cast<void>(scene.SendOther(WM_MBUTTONDOWN, MK_LBUTTON | MK_MBUTTON, MAKELPARAM(210, grab.y)));
    static_cast<void>(scene.SendOther(WM_MBUTTONUP, MK_LBUTTON, MAKELPARAM(210, grab.y)));
    static_cast<void>(scene.SendOther(WM_RBUTTONDOWN, MK_LBUTTON | MK_RBUTTON, MAKELPARAM(210, grab.y)));
    static_cast<void>(scene.SendOther(WM_RBUTTONUP, MK_LBUTTON, MAKELPARAM(210, grab.y)));
    Require(scene.slider->GetValue() == held && scene.host.GetCapturedControl() == scene.slider,
            "W5.8 review 3 H1: the mouse's presses, moves and releases never reach the finger's Slider nor end its gesture");
    fake.Touch(1u, POINT{20, grab.y}, kTouchMove);
    Require(scene.Send(WM_POINTERUPDATE, 1u), "the finger drags");
    Require(scene.slider->GetValue() < held, "and still drives its Slider");
    fake.Touch(1u, POINT{20, grab.y}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 1u), "the finger lifts");
    Require(scene.host.GetCapturedControl() == nullptr, "ending its gesture");

    // The mouse's left button is still down: the rest of that consumed press stays consumed.
    static_cast<void>(scene.SendOther(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(50, 30)));
    static_cast<void>(scene.SendOther(WM_LBUTTONUP, 0u, MAKELPARAM(50, 30)));
    Require(scene.probeLog.move == 0u && scene.probeLog.up == 0u && scene.probeLog.down == 0u,
            "W5.8 review 3 H1 and M3: the rest of the consumed mouse press reaches no control after the finger lifted");
    static_cast<void>(scene.SendOther(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(50, 30)));
    static_cast<void>(scene.SendOther(WM_LBUTTONUP, 0u, MAKELPARAM(50, 30)));
    Require(scene.probeLog.down == 1u && scene.probeLog.up == 1u, "once its buttons are up the mouse clicks again");
}

// Review 3, M3 and M4: a press refused because another pointer's slot holds its control stays refused until that pointer
// ends: a contact's later moves, release and long press, and the mouse's moves and release with its buttons down, reach no
// control even after the slot is freed; a middle press there is refused the same way. A refused press forgets only its own
// pending double click, never another pointer's.
void TestPointerContactsConsumedPressStaysConsumedUntilItEnds()
{
    ProbeScene scene;
    FakePointers fake;
    const auto holdLowerWithASecondary = [&](UINT32 first, UINT32 second)
    {
        fake.Touch(first, POINT{50, 50}, kTouchDown);
        Require(scene.Send(WM_POINTERDOWN, first), "a finger presses the upper control");
        fake.Touch(second, POINT{50, 150}, kTouchDown);
        Require(scene.Send(WM_POINTERDOWN, second), "a second finger presses the lower control");
        fake.Touch(first, POINT{50, 50}, kTouchUp);
        Require(scene.Send(WM_POINTERUP, first), "the first finger lifts");
        Require(DxUi::PointerContactAccess::ContactCapture(scene.host, second) == scene.lower, "the second finger's slot holds the lower control");
    };
    // A contact.
    holdLowerWithASecondary(1u, 2u);
    fake.SetTimeMs(1000u);
    fake.Touch(3u, POINT{60, 160}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 3u), "a new primary finger presses the held control: refused");
    fake.Touch(2u, POINT{50, 150}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 2u), "the slot's finger lifts, freeing the control");
    const size_t downs = scene.lowerLog.down;
    const size_t ups   = scene.lowerLog.up;
    fake.Touch(3u, POINT{61, 160}, kTouchMove);
    Require(scene.Send(WM_POINTERUPDATE, 3u), "the refused finger moves");
    fake.SetTimeMs(1000u + 1500u);
    fake.Touch(3u, POINT{61, 160}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 3u), "and lifts after the hold time");
    Require(scene.lowerLog.down == downs && scene.lowerLog.up == ups && scene.lowerLog.move == 0u && scene.lowerLog.rightDown == 0u &&
                scene.lowerLog.rightUp == 0u,
            "W5.8 review 3 M3: the refused contact's move, release and long press never reach the freed control");

    // The mouse.
    holdLowerWithASecondary(4u, 5u);
    static_cast<void>(scene.SendOther(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(60, 160)));
    fake.Touch(5u, POINT{50, 150}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 5u), "the slot's finger lifts");
    const size_t upsBefore = scene.lowerLog.up;
    static_cast<void>(scene.SendOther(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(70, 160)));
    static_cast<void>(scene.SendOther(WM_LBUTTONUP, 0u, MAKELPARAM(70, 160)));
    Require(scene.lowerLog.move == 0u && scene.lowerLog.up == upsBefore,
            "W5.8 review 3 M3: the refused mouse press's moves and release never reach the freed control");

    // The middle button (M4).
    holdLowerWithASecondary(6u, 7u);
    static_cast<void>(scene.SendOther(WM_MBUTTONDOWN, MK_MBUTTON, MAKELPARAM(60, 160)));
    static_cast<void>(scene.SendOther(WM_MBUTTONUP, 0u, MAKELPARAM(60, 160)));
    Require(scene.lowerLog.middleDown == 0u && scene.lowerLog.middleUp == 0u,
            "W5.8 review 3 M4: a middle press and release on a control a contact holds are consumed");
    fake.Touch(7u, POINT{50, 150}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 7u), "the slot's finger lifts");

    // A refused contact press leaves the mouse's pending double click alone (any press of the click-counting pointers
    // themselves replaces it, so the slot is taken first).
    fake.Touch(8u, POINT{220, 300}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 8u), "a finger presses an empty part of the window");
    fake.Touch(9u, POINT{50, 150}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 9u), "a second finger's slot holds the lower control");
    fake.Touch(8u, POINT{220, 300}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 8u), "the first finger lifts");
    Require(scene.SendOther(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(40, 40)), "the mouse presses the upper control");
    Require(scene.SendOther(WM_LBUTTONUP, 0u, MAKELPARAM(40, 40)), "and releases");
    fake.Touch(10u, POINT{60, 160}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 10u), "a new primary finger presses the held control: refused");
    const size_t doubleClicks = scene.upperLog.doubleClick;
    Require(scene.SendOther(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(40, 40)), "the mouse presses the upper control again");
    Require(scene.SendOther(WM_LBUTTONUP, 0u, MAKELPARAM(40, 40)), "and releases");
    Require(scene.upperLog.doubleClick == doubleClicks + 1u, "W5.8 review 3: the refused contact press left the mouse's double click alone");
}

// Review 3, M1: a secondary pen that lifted inside its own press handler's nested loop (a context menu) holds no slot
// afterwards: it hovers on, and its control is free for other pointers.
void TestPointerContactsSecondaryContactLiftedInANestedLoopHoldsNoSlot()
{
    ProbeScene scene;
    FakePointers fake;
    fake.Touch(1u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger holds the upper control");
    scene.lowerLog.onDown = [&](DxUi::ControlHost&)
    {
        fake.Pen(4u, POINT{50, 150}, kPenUp, 0u, 0, 0, PEN_FLAG_BARREL);
        static_cast<void>(scene.Send(WM_POINTERUP, 4u));
    };
    fake.Pen(4u, POINT{50, 150}, kPenDown, 300u, 0, 0, PEN_FLAG_BARREL);
    Require(scene.Send(WM_POINTERDOWN, 4u), "a secondary pen presses the lower control with its barrel; its handler's loop sees it lift");
    scene.lowerLog.onDown = nullptr;
    Require(scene.lowerLog.rightDown == 1u, "the press reached the control");
    Require(DxUi::PointerContactAccess::ContactCapture(scene.host, 4u) == nullptr,
            "W5.8 review 3 M1: a secondary contact that lifted in its handler's nested loop holds no slot");
    fake.Touch(1u, POINT{50, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 1u), "the finger lifts");
    Require(scene.SendOther(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(50, 150)), "the mouse presses the lower control");
    Require(scene.lowerLog.down == 1u, "and reaches it: nothing holds it");
    Require(scene.SendOther(WM_LBUTTONUP, 0u, MAKELPARAM(50, 150)), "the mouse releases");
}

// Review 3: the held-gesture query covers the Splitter, the ColorPicker and a scrollbar thumb, answers for a pointer press
// only (a key holding the password reveal button is no held pointer press), and a Splitter or ColorPicker drag held still and
// lifted is never canceled by a long press.
void TestPointerContactsHeldGesturesOfEveryKind()
{
    DxUi::WindowHost host;
    auto theme          = DxUi::MakeDefaultThemePalette(false);
    theme.reducedMotion = true;
    host.SetTheme(theme);
    auto root      = std::make_unique<DxUi::Panel>();
    auto* splitter = root->AddChild<DxUi::Splitter>();
    auto* picker   = root->AddChild<DxUi::ColorPicker>();
    auto* scroll   = root->AddChild<DxUi::ScrollPanel>();
    auto* field    = root->AddChild<DxUi::TextField>(L"secret-token");
    size_t cancels = 0u;
    splitter->SetOrientation(DxUi::SplitterOrientation::Vertical);
    splitter->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 100.0f));
    splitter->SetPosition(100.0f);
    splitter->SetOnChange([&cancels](DxUi::SplitterChange change) { cancels += change.phase == DxUi::SplitterChangePhase::Cancel ? 1u : 0u; });
    picker->SetBounds(D2D1::RectF(0.0f, 120.0f, DxUi::ColorPicker::kDefaultWidthDip, 120.0f + DxUi::ColorPicker::kDefaultHeightDip));
    picker->SetOnChange([&cancels](DxUi::ColorPickerChange change) { cancels += change.phase == DxUi::ColorPickerChangePhase::Cancel ? 1u : 0u; });
    scroll->SetBounds(D2D1::RectF(320.0f, 0.0f, 520.0f, 100.0f));
    scroll->AddChild<DxUi::Panel>()->SetBounds(D2D1::RectF(320.0f, 0.0f, 500.0f, 400.0f));
    scroll->SetContentHeight(400.0f);
    field->SetMasked(true);
    field->SetPasswordRevealMode(DxUi::PasswordRevealMode::Peek);
    field->SetBounds(D2D1::RectF(320.0f, 200.0f, 520.0f, 232.0f));
    host.SetRoot(std::move(root));
    host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 600.0f, 600.0f));
    FakePointers fake;
    UINT32 id        = 1u;
    const auto press = [&](POINT point)
    {
        fake.SetTimeMs(1000u * id);
        fake.Touch(id, point, kTouchDown);
        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, WM_POINTERDOWN, MAKEWPARAM(static_cast<WORD>(id), 0u), 0, handled));
        return DxUi::HeldPressAccess::PressIsHeldGesture(host.GetCapturedControl());
    };
    const auto liftLate = [&](POINT point)
    {
        fake.SetTimeMs(1000u * id + 1500u);
        fake.Touch(id, point, kTouchUp);
        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, WM_POINTERUP, MAKEWPARAM(static_cast<WORD>(id), 0u), 0, handled));
        ++id;
    };
    Require(press(POINT{103, 50}), "W5.8 review 3: a Splitter drag is a held gesture");
    liftLate(POINT{103, 50});
    const D2D1_RECT_F field2 = picker->GetFieldRect();
    const POINT fieldPoint{static_cast<LONG>((field2.left + field2.right) * 0.5f), static_cast<LONG>((field2.top + field2.bottom) * 0.5f)};
    Require(press(fieldPoint), "W5.8 review 3: a ColorPicker field drag is a held gesture");
    liftLate(fieldPoint);
    Require(cancels == 0u, "W5.8 review 3: neither held drag is canceled by a long press");
    Require(press(POINT{516, 6}), "W5.8 review 3: a ScrollPanel scrollbar thumb drag is a held gesture");
    liftLate(POINT{516, 6});

    // The reveal button held by the keyboard (Tab to it, Space held) is no pointer press.
    host.SetFocusControl(field, false);
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_KEYDOWN, VK_TAB, 1, handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_KEYDOWN, VK_SPACE, 1, handled));
    Require(field->GetPasswordRevealState() == DxUi::PasswordRevealState::Visible, "Space held on the reveal button shows the password");
    Require(! DxUi::HeldPressAccess::PressIsHeldGesture(field), "W5.8 review 3: a key holding the reveal button is no held pointer press");
}

// Review 4, M2: a pen whose press was refused (a secondary contact's slot holds the control) is refused only until it lifts:
// hovering on afterwards it gives the host's hover again, and the hover it gave before its press moves on.
void TestPointerContactsRefusedPenHoversAgainAfterItsLift()
{
    ProbeScene scene;
    FakePointers fake;
    fake.Touch(1u, POINT{220, 300}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger presses an empty part of the window");
    fake.Touch(2u, POINT{50, 150}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 2u), "a second finger's slot holds the lower control");
    fake.Touch(1u, POINT{220, 300}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 1u), "the first finger lifts");
    fake.Pen(5u, POINT{60, 160}, kPenHover);
    Require(scene.Send(WM_POINTERUPDATE, 5u), "a pen hovers over the lower control");
    fake.Pen(5u, POINT{60, 160}, kPenDown, 300u);
    Require(scene.Send(WM_POINTERDOWN, 5u), "the pen presses the lower control: refused");
    fake.Pen(5u, POINT{60, 160}, kPenUp);
    Require(scene.Send(WM_POINTERUP, 5u), "and lifts");
    Require(scene.lowerLog.down == 1u && scene.lowerLog.up == 0u, "the refused press and its lift reached no control");
    fake.Pen(5u, POINT{60, 40}, kPenHover);
    Require(scene.Send(WM_POINTERUPDATE, 5u), "the pen hovers over the upper control");
    Require(scene.upperLog.hoverEnter == 1u && scene.lowerLog.hoverEnter == scene.lowerLog.hoverLeave,
            "W5.8 review 4 M2: a refused pen hovers normally again after its lift, and its earlier hover is cleared");
    fake.Touch(2u, POINT{50, 150}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 2u), "the slot's finger lifts");
}

// Review 5, L-e: a pen whose press was refused and whose lift a DxUi menu's loop took (ContactLiftedElsewhere, no menu here)
// is refused no longer: hovering on, it gives the host's hover again.
void TestPointerContactsRefusedPenLiftedElsewhereHoversAgain()
{
    ProbeScene scene;
    FakePointers fake;
    fake.Touch(1u, POINT{220, 300}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger presses an empty part of the window");
    fake.Touch(2u, POINT{50, 150}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 2u), "a second finger's slot holds the lower control");
    fake.Touch(1u, POINT{220, 300}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 1u), "the first finger lifts");
    fake.Pen(5u, POINT{60, 160}, kPenDown, 300u);
    Require(scene.Send(WM_POINTERDOWN, 5u), "the pen presses the lower control: refused");
    Require(scene.lowerLog.down == 1u, "the refused press reached no control");
    DxUi::PointerContactAccess::ContactLiftedElsewhere(scene.host, 5u);
    fake.Pen(5u, POINT{60, 40}, kPenHover);
    Require(scene.Send(WM_POINTERUPDATE, 5u), "the pen hovers over the upper control");
    Require(scene.upperLog.hoverEnter == 1u, "W5.8 review 5 L-e: a refused pen whose lift a menu loop took hovers normally again");
    fake.Touch(2u, POINT{50, 150}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 2u), "the slot's finger lifts");
}

// Review 5, M-a: a DxUi menu opened from inside a contact's press handler on a native host that is not the menu's owner window
// (here a host without a window) names that contact as its opening contact, for the primary contact and for a secondary
// contact (with its button); its lift, which the menu loop takes, is told to the host silently and the contact's later lift
// reaches no control.
void TestPointerContactsOpeningContactIsTheOneBeingDelivered()
{
    ProbeScene scene;
    FakePointers fake;
    uint32_t opening      = 0u;
    bool secondButton     = false;
    scene.upperLog.onDown = [&](DxUi::ControlHost&)
    {
        scene.upperLog.onDown = nullptr;
        opening               = DxUi::MenuLoopOpeningContact(nullptr, &secondButton);
    };
    fake.Touch(1u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger presses the upper control");
    Require(opening == 1u && ! secondButton, "W5.8 review 5 M-a: inside the primary press's handler that contact is the menu loop's opening contact");
    fake.Touch(1u, POINT{50, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 1u), "the finger lifts");

    fake.Touch(1u, POINT{220, 300}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger presses an empty part of the window");
    opening               = 0u;
    scene.lowerLog.onDown = [&](DxUi::ControlHost&)
    {
        scene.lowerLog.onDown = nullptr;
        opening               = DxUi::MenuLoopOpeningContact(nullptr, &secondButton);
        DxUi::PointerContactAccess::ContactLiftedElsewhere(scene.host, 5u);
    };
    fake.Pen(5u, POINT{60, 160}, kPenDown, 300u, 0, 0, PEN_FLAG_BARREL);
    Require(scene.Send(WM_POINTERDOWN, 5u), "a secondary pen's barrel press reaches the lower control");
    Require(scene.lowerLog.rightDown == 1u, "the barrel press is the secondary button's");
    Require(opening == 5u && secondButton, "W5.8 review 5 M-a: inside the secondary press's handler that contact is the opening contact, with its button");
    Require(DxUi::PointerContactAccess::ContactCapture(scene.host, 5u) == nullptr, "after the loop took its lift the pen holds no slot");
    fake.Pen(5u, POINT{60, 160}, kPenUp, 0u, 0, 0, PEN_FLAG_BARREL);
    static_cast<void>(scene.Send(WM_POINTERUP, 5u));
    Require(scene.lowerLog.rightUp == 0u && scene.lowerLog.up == 0u, "W5.8 review 5 M-a: the opening pen's later lift reaches no control");
    fake.Touch(1u, POINT{220, 300}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 1u), "the first finger lifts");
    Require(DxUi::MenuLoopOpeningContact(nullptr) == 0u, "outside every delivery no contact opens a menu");
}

// Review 4, M3: a primary contact whose end never reached the host (Windows no longer knows it) does not consume the mouse:
// at the next mouse message the host ends it as a capture loss, once, and the mouse's press reaches the control under it.
void TestPointerContactsDeadPrimaryContactFreesTheMouse()
{
    ProbeScene scene;
    FakePointers fake;
    fake.Touch(1u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger presses the upper control");
    Require(scene.host.GetCapturedControl() == scene.upper, "and holds the host's capture");
    fake.Forget(1u); // its lift never arrives, and Windows no longer knows it
    Require(scene.SendOther(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(60, 160)), "the mouse presses the lower control");
    Require(scene.lowerLog.down == 1u, "W5.8 review 4 M3: the mouse's press reaches the control under it once the dead contact ended");
    Require(scene.upperLog.captureLost == 1u, "W5.8 review 4 M3: the dead contact's control lost its capture once");
    Require(scene.SendOther(WM_LBUTTONUP, 0u, MAKELPARAM(60, 160)), "the mouse releases");
    Require(scene.lowerLog.up == 1u && scene.upperLog.captureLost == 1u, "the release reaches the lower control and nothing else happens");
}

// Review 4, L4: a contact pressed while a mouse press a control took is still held (a middle press, which takes no capture)
// is secondary, as when the mouse holds the capture: the mouse's release still reaches its control.
void TestPointerContactsContactDuringAHeldMousePressIsSecondary()
{
    ProbeScene scene;
    FakePointers fake;
    Require(scene.SendOther(WM_MBUTTONDOWN, MK_MBUTTON, MAKELPARAM(60, 160)), "the mouse's middle press reaches the lower control");
    Require(scene.lowerLog.middleDown == 1u && scene.host.GetCapturedControl() == nullptr, "and takes no capture");
    fake.Touch(1u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger presses the upper control");
    Require(scene.SendOther(WM_MBUTTONUP, 0u, MAKELPARAM(60, 160)), "the mouse releases its middle button");
    Require(scene.lowerLog.middleUp == 1u, "W5.8 review 4 L4: the held mouse press's release reaches its control though a finger went down meanwhile");
    fake.Touch(1u, POINT{50, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 1u), "the finger lifts");
    Require(scene.upperLog.down == 1u && scene.upperLog.up == 1u, "the finger's own press and lift reach its control");
}

namespace
{
// A finger presses the upper control, moves in it and lifts: it must be primary (the host's capture, and its move hovers).
void RequireNextTouchIsPrimary(ProbeScene& scene, FakePointers& fake, UINT32 id, const char* message)
{
    fake.Touch(id, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, id), "a finger presses the upper control");
    Require(scene.host.GetCapturedControl() == scene.upper, message);
    fake.Touch(id, POINT{52, 50}, kTouchMove);
    Require(scene.Send(WM_POINTERUPDATE, id), "and moves in it");
    Require(scene.upperLog.hoverEnter == 1u, "the primary contact's move hovers its control");
    fake.Touch(id, POINT{52, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, id), "the finger lifts");
}
} // namespace

// Review 5, M-b: only a mouse press a control handled holds the mouse. One on an empty part of the window (its release may
// never reach the host: no capture) leaves the next touch primary.
void TestPointerContactsUnhandledMousePressLeavesTheNextContactPrimary()
{
    ProbeScene scene;
    FakePointers fake;
    static_cast<void>(scene.SendOther(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(220, 300)));
    Require(scene.host.GetCapturedControl() == nullptr, "a mouse press on an empty part of the window takes no capture");
    RequireNextTouchIsPrimary(scene, fake, 1u, "W5.8 review 5 M-b: a mouse press no control handled leaves the next touch primary");
}

// Review 5, M-b: a deactivation forgets a held mouse press even when the host has no contact table.
void TestPointerContactsDeactivationForgetsAHeldMousePress()
{
    ProbeScene scene;
    FakePointers fake;
    Require(scene.SendOther(WM_MBUTTONDOWN, MK_MBUTTON, MAKELPARAM(60, 160)), "the mouse's middle press reaches the lower control");
    static_cast<void>(scene.SendOther(WM_ACTIVATE, MAKEWPARAM(WA_INACTIVE, 0), 0));
    Require(! DxUi::PointerContactAccess::HasContactTable(scene.host), "the host has no contact table at its deactivation");
    RequireNextTouchIsPrimary(scene, fake, 2u, "W5.8 review 5 M-b: a deactivation forgets the held mouse press, with no contact table");
}

// Review 5, M-b: the host's own loss of capture (no window gaining it) forgets a held mouse press.
void TestPointerContactsOwnCaptureLossForgetsAHeldMousePress()
{
    ProbeScene scene;
    FakePointers fake;
    Require(scene.SendOther(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(60, 160)), "the mouse presses the lower control");
    Require(scene.host.GetCapturedControl() == scene.lower, "and takes the capture");
    static_cast<void>(scene.SendOther(WM_CAPTURECHANGED, 0u, 0));
    RequireNextTouchIsPrimary(scene, fake, 3u, "W5.8 review 5 M-b: the host's own loss of capture forgets the held mouse press");
}

// Review 5, M-b: the mouse leaving the window while the host holds no capture forgets a held mouse press (a middle press).
void TestPointerContactsMouseLeaveForgetsAHeldMousePress()
{
    ProbeScene scene;
    FakePointers fake;
    Require(scene.SendOther(WM_MBUTTONDOWN, MK_MBUTTON, MAKELPARAM(60, 160)), "the mouse's middle press reaches the lower control");
    static_cast<void>(scene.SendOther(WM_MOUSELEAVE));
    RequireNextTouchIsPrimary(scene, fake, 4u, "W5.8 review 5 M-b: the mouse leaving the window without a capture forgets its held press");
}

// Review 6, L1: a press whose handler loses the mouse holds nothing afterwards. A right press whose handler deactivates the
// window (as a modal dialog or a menu opened on the press does) leaves the next touch primary; so does a middle press whose
// handler deactivates the host, or ends a menu loop: the clear inside the handler sticks.
void TestPointerContactsPressHandlerThatLosesTheMouseHoldsNothing()
{
    {
        WindowProbeScene scene;
        const HWND hwnd = scene.window.Hwnd();
        auto& host      = scene.window.Host();
        FakePointers fake;
        scene.lowerLog.onDown = [&](DxUi::ControlHost&) { static_cast<void>(SendMessageW(hwnd, WM_ACTIVATE, MAKEWPARAM(WA_INACTIVE, 0), 0)); };
        const LPARAM lowerPx  = MAKELPARAM(std::lround(host.DipsToPixels(30.0f)), std::lround(host.DipsToPixels(100.0f)));
        static_cast<void>(SendMessageW(hwnd, WM_RBUTTONDOWN, MK_RBUTTON, lowerPx));
        scene.lowerLog.onDown = nullptr;
        Require(scene.lowerLog.rightDown == 1u, "the mouse's right press reaches the lower control, whose handler deactivates the window");
        fake.Touch(1u, scene.Screen(30.0f, 20.0f), kTouchDown);
        static_cast<void>(scene.Send(WM_POINTERDOWN, 1u));
        Require(host.GetCapturedControl() == scene.upper, "W5.8 review 6 L1: after a right press whose handler lost the mouse, the next touch is primary");
        fake.Touch(1u, scene.Screen(30.0f, 20.0f), kTouchUp);
        static_cast<void>(scene.Send(WM_POINTERUP, 1u));
    }
    {
        ProbeScene scene;
        FakePointers fake;
        scene.lowerLog.onMiddleDown = [&](DxUi::ControlHost&) { static_cast<void>(scene.SendOther(WM_ACTIVATE, MAKEWPARAM(WA_INACTIVE, 0), 0)); };
        Require(scene.SendOther(WM_MBUTTONDOWN, MK_MBUTTON, MAKELPARAM(60, 160)), "a middle press whose handler deactivates the host");
        scene.lowerLog.onMiddleDown = nullptr;
        RequireNextTouchIsPrimary(scene, fake, 2u, "W5.8 review 6 L1: a deactivation inside the press's handler forgets the press");
    }
    {
        ProbeScene scene;
        FakePointers fake;
        scene.lowerLog.onMiddleDown = [&](DxUi::ControlHost&) { DxUi::EndMenuLoopMouseHold(nullptr); };
        Require(scene.SendOther(WM_MBUTTONDOWN, MK_MBUTTON, MAKELPARAM(60, 160)), "a middle press whose handler ran a menu loop");
        scene.lowerLog.onMiddleDown = nullptr;
        RequireNextTouchIsPrimary(scene, fake, 3u, "W5.8 review 6 L1: a menu loop that ends forgets the delivering host's held mouse press");
    }
}

// Review 6, L1: a press that holds nothing puts back the value the flag had: a middle press a control handled stays held
// through a right press no control handles, so the next touch is secondary (a middle press takes no capture, so only the
// held flag makes the touch secondary).
void TestPointerContactsUnhandledPressKeepsAnEarlierHeldButton()
{
    ProbeScene scene;
    FakePointers fake;
    Require(scene.SendOther(WM_MBUTTONDOWN, MK_MBUTTON, MAKELPARAM(60, 160)), "the mouse's middle press reaches the lower control");
    static_cast<void>(scene.SendOther(WM_RBUTTONDOWN, MK_MBUTTON | MK_RBUTTON, MAKELPARAM(220, 300)));
    Require(scene.host.GetCapturedControl() == nullptr, "a right press on an empty part of the window takes no capture");
    fake.Touch(1u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger presses the upper control");
    Require(scene.host.GetCapturedControl() == nullptr, "W5.8 review 6 L1: an unhandled press keeps an earlier held button: the touch is secondary");
    fake.Touch(1u, POINT{50, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 1u), "the finger lifts");
    static_cast<void>(scene.SendOther(WM_MBUTTONUP, 0u, MAKELPARAM(60, 160)));
}

// Review 5, L-g: a mouse move with no button held ends the rest of a consumed mouse press and is then judged as any other
// mouse move: while a contact is pressed as primary it is consumed too.
void TestPointerContactsButtonlessMoveAfterAConsumedPressStaysConsumed()
{
    ProbeScene scene;
    FakePointers fake;
    fake.Touch(1u, POINT{50, 50}, kTouchDown);
    Require(scene.Send(WM_POINTERDOWN, 1u), "a finger presses the upper control");
    static_cast<void>(scene.SendOther(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(60, 40)));
    const size_t moves = scene.upperLog.move;
    static_cast<void>(scene.SendOther(WM_MOUSEMOVE, 0u, MAKELPARAM(70, 40)));
    Require(scene.upperLog.move == moves, "W5.8 review 5 L-g: a buttonless mouse move after a consumed press never reaches the finger's control");
    Require(scene.host.GetCapturedControl() == scene.upper, "the finger keeps its capture");
    fake.Touch(1u, POINT{50, 50}, kTouchUp);
    Require(scene.Send(WM_POINTERUP, 1u), "the finger lifts");
}

// A host that never sees a touch or pen contact allocates no contact table: a mouse press and release alone leave none.
void TestPointerContactsMouseAloneAllocatesNoContactTable()
{
    ProbeScene scene;
    Require(scene.SendOther(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(60, 160)), "the mouse presses the lower control");
    Require(scene.SendOther(WM_LBUTTONUP, 0u, MAKELPARAM(60, 160)), "and releases it");
    Require(scene.lowerLog.down == 1u && scene.lowerLog.up == 1u, "the click reaches the lower control");
    Require(! DxUi::PointerContactAccess::HasContactTable(scene.host), "W5.8: a mouse press and release alone leave the host without a contact table");
}
#pragma warning(pop)
