#include "Controls.Tests.DxUiTestHelpers.h"
#include "Support/WorkCounters.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <limits>

namespace
{
using DxUi::WindowHostBitmapCapture;

std::shared_ptr<int> MakeRetainedCallbackCleanupThatClearsRoot(DxUi::WindowHost& host, bool& cleanupRan)
{
    return std::shared_ptr<int>(new int(1),
                                [&host, &cleanupRan](int* value)
    {
        delete value;
        cleanupRan = true;
        host.SetRoot({});
    });
}

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class StripedBackdropControl final : public DxUi::Control
{
public:
    explicit StripedBackdropControl(LONG stripeWidthPx = 12) noexcept : _stripeWidthPx((std::max)(1l, stripeWidthPx))
    {
    }

    void Paint(DxUi::WindowHost& host) const override
    {
        auto* const dc = host.GetDeviceContext();
        if (! dc)
        {
            return;
        }

        const D2D1_RECT_F bounds      = host.GetClientBoundsDip();
        const LONG left               = static_cast<LONG>(std::floor(bounds.left));
        const LONG right              = static_cast<LONG>(std::ceil(bounds.right));
        const D2D1_COLOR_F evenStripe = D2D1::ColorF(0.94f, 0.97f, 1.00f, 1.0f);
        const D2D1_COLOR_F oddStripe  = D2D1::ColorF(0.03f, 0.16f, 0.34f, 1.0f);

        for (LONG x = left; x < right; ++x)
        {
            const LONG stripeIndex = (x - left) / _stripeWidthPx;
            if (auto* const brush = host.GetSolidBrush((stripeIndex & 1) == 0 ? evenStripe : oddStripe))
            {
                dc->FillRectangle(D2D1::RectF(static_cast<float>(x), bounds.top, static_cast<float>(x + 1), bounds.bottom), brush);
            }
        }
    }

private:
    LONG _stripeWidthPx = 12;
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class OverlayPaintProbeControl final : public DxUi::Control
{
public:
    void Paint(DxUi::WindowHost&) const override
    {
    }

    void PaintOverlay(DxUi::WindowHost& host) const override
    {
        auto* const dc = host.GetDeviceContext();
        if (! dc)
        {
            return;
        }

        auto* const brush = host.GetSolidBrush(D2D1::ColorF(1.0f, 0.0f, 0.0f, 1.0f));
        if (brush)
        {
            dc->FillRectangle(GetBounds(), brush);
        }
    }
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class PointerSinkControl final : public DxUi::Control
{
public:
    void Paint(DxUi::WindowHost&) const override
    {
    }

    bool OnMouseDown(DxUi::WindowHost&, D2D1_POINT_2F, bool rightButton, UINT) override
    {
        if (rightButton)
        {
            return false;
        }

        ++_mouseDownCount;
        return true;
    }

    [[nodiscard]] size_t MouseDownCount() const noexcept
    {
        return _mouseDownCount;
    }

private:
    size_t _mouseDownCount = 0u;
};
#pragma warning(pop)

WindowHostBitmapCapture CaptureAttachedHostWindowBitmapForComboSuite(AttachedHostWindow& window, const char* context)
{
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages();
    RedrawWindow(window.Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    window.PumpMessages();

    WindowHostBitmapCapture capture;
    Require(window.Host().DebugCaptureBitmap(capture), context);
    return capture;
}

[[nodiscard]] uint32_t GetCapturePixelBgra(const WindowHostBitmapCapture& capture, UINT xPx, UINT yPx) noexcept
{
    if (xPx >= capture.widthPx || yPx >= capture.heightPx)
    {
        return 0u;
    }

    const size_t base = (static_cast<size_t>(yPx) * static_cast<size_t>(capture.widthPx) + static_cast<size_t>(xPx)) * 4u;
    if ((base + 3u) >= capture.bgraPixels.size())
    {
        return 0u;
    }

    return static_cast<uint32_t>(capture.bgraPixels[base + 0u]) | (static_cast<uint32_t>(capture.bgraPixels[base + 1u]) << 8u) |
           (static_cast<uint32_t>(capture.bgraPixels[base + 2u]) << 16u) | (static_cast<uint32_t>(capture.bgraPixels[base + 3u]) << 24u);
}

[[nodiscard]] uint32_t ComputeRgbDelta(uint32_t lhsBgra, uint32_t rhsBgra) noexcept
{
    const auto channel = [](uint32_t color, UINT shift) noexcept { return static_cast<int>((color >> shift) & 0xFFu); };

    return static_cast<uint32_t>(std::abs(channel(lhsBgra, 0u) - channel(rhsBgra, 0u)) + std::abs(channel(lhsBgra, 8u) - channel(rhsBgra, 8u)) +
                                 std::abs(channel(lhsBgra, 16u) - channel(rhsBgra, 16u)));
}

[[nodiscard]] bool PostHostLeftClickForComboSuite(HWND hwnd, POINT screenPoint) noexcept
{
    POINT clientPoint = screenPoint;
    if (! hwnd || ScreenToClient(hwnd, &clientPoint) == FALSE)
    {
        return false;
    }

    const LPARAM lParam = MAKELPARAM(static_cast<WORD>(static_cast<SHORT>(clientPoint.x)), static_cast<WORD>(static_cast<SHORT>(clientPoint.y)));
    return PostMessageW(hwnd, WM_MOUSEMOVE, 0, lParam) != FALSE && PostMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, lParam) != FALSE &&
           PostMessageW(hwnd, WM_LBUTTONUP, 0, lParam) != FALSE;
}

template <typename Predicate> [[nodiscard]] bool PumpComboSuiteMessagesUntil(AttachedHostWindow& window, DWORD timeoutMs, Predicate&& predicate)
{
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    while (GetTickCount64() <= deadline)
    {
        window.PumpMessages();
        if (predicate())
        {
            return true;
        }
        Sleep(10);
    }
    window.PumpMessages();
    return predicate();
}

[[nodiscard]] size_t CountWarmSaturatedPixels(const WindowHostBitmapCapture& capture) noexcept
{
    size_t count = 0u;
    for (size_t pixelIndex = 0u; pixelIndex < static_cast<size_t>(capture.widthPx) * static_cast<size_t>(capture.heightPx); ++pixelIndex)
    {
        const size_t base = pixelIndex * 4u;
        if ((base + 3u) >= capture.bgraPixels.size())
        {
            break;
        }

        const uint8_t b = capture.bgraPixels[base + 0u];
        const uint8_t g = capture.bgraPixels[base + 1u];
        const uint8_t r = capture.bgraPixels[base + 2u];
        const uint8_t a = capture.bgraPixels[base + 3u];
        if (a >= 240u && r >= 170u && g >= 40u && g <= 220u && b <= 120u && r >= static_cast<uint8_t>((std::min)(255, g + 20)) &&
            g >= static_cast<uint8_t>((std::min)(255, b + 15)))
        {
            ++count;
        }
    }
    return count;
}

void EmitColorGlyphPixelCountForTest(std::wstring_view detail, const WindowHostBitmapCapture& capture, size_t warmPixelCount) noexcept
{
    if (! DxUi::Debug::Perf::IsCaptureEnabled())
    {
        return;
    }

    const size_t pixelCount = static_cast<size_t>(capture.widthPx) * static_cast<size_t>(capture.heightPx);
    DxUi::Debug::Perf::Emit(L"dxui.textinput.color_glyph_pixel_count", detail, 0, warmPixelCount, pixelCount, S_OK);
}

void TestComboRightClickInvokesContextMenuWithoutOpeningPopup()
{
    using namespace DxUi;

    RecordingContextMenuInvocation contextMenu;
    WindowHost host;
    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));
    combo->SetItems({ComboBox::Item{L"alpha", L"Alpha"}, ComboBox::Item{L"beta", L"Beta"}});
    combo->SetSelectedIndex(0u);
    combo->SetOnContextMenu([&](POINT point, bool keyboardInvocation) { contextMenu.Record(point, keyboardInvocation); });

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 40.0f));
    host.SetFocusControl(combo);

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_RBUTTONDOWN, 0, MAKELPARAM(172, 14), handled));
    Require(handled, "non-editable combo right-click is handled");
    Require(contextMenu.count == 1u, "non-editable combo right-click invokes one context menu");
    Require(! contextMenu.lastKeyboardInvocation, "non-editable combo right-click reports pointer invocation");
    Require(contextMenu.lastPoint.x == 172 && contextMenu.lastPoint.y == 14,
            "non-editable combo right-click uses the hit point as its client anchor on the detached host");
    Require(host.GetFocusControl() == combo, "non-editable combo right-click keeps focus on the combo");
    Require(! host.HasActiveTextInput(), "non-editable combo right-click does not activate text input");
    Require(! combo->DebugIsPopupOpen(), "non-editable combo right-click does not open the popup");
}

void TestComboBoxClosesOnFocusLoss()
{
    using namespace DxUi;

    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* combo  = root->AddChild<ComboBox>();
    auto* button = root->AddChild<Button>(L"Other");
    combo->SetBounds(D2D1::RectF(0.0f, 0.0f, 120.0f, 28.0f));
    button->SetBounds(D2D1::RectF(0.0f, 36.0f, 120.0f, 64.0f));
    combo->SetItems({ComboBox::Item{L"one", L"One"}, ComboBox::Item{L"two", L"Two"}});

    host.SetRoot(std::move(root));
    host.SetFocusControl(combo);

    Require(combo->OnKeyDown(host, VK_RETURN, 0), "combo enter opens popup");
    const auto openBounds = combo->GetHitBounds();
    Require(openBounds.bottom > combo->GetBounds().bottom, "open combo expands hit bounds");

    host.SetFocusControl(button);
    const auto closedBounds = combo->GetHitBounds();
    Require(closedBounds.bottom == combo->GetBounds().bottom, "combo popup closes on focus loss");
}

// A Space or Enter pressed with Alt held is the system's or the application's (Alt+Space opens the window menu): a selection-only
// ComboBox neither opens nor closes its list for it, open or closed. F4 without Alt, Alt+Down and Alt+Up stay its own; Ctrl and
// Shift change nothing.
void TestComboBoxLeavesAltHeldSpaceAndEnterToTheSystem()
{
    using namespace DxUi;

    WindowHost host;
    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetBounds(D2D1::RectF(0.0f, 0.0f, 120.0f, 28.0f));
    combo->SetItems({ComboBox::Item{L"one", L"One"}, ComboBox::Item{L"two", L"Two"}});
    combo->SetEditable(false);
    host.SetRoot(std::move(root));
    host.SetFocusControl(combo);

    // Counted for both keys, closed and open, before anything is required, so a run on the code before the correction names each.
    size_t closedHandled = 0u, closedOpened = 0u, openHandled = 0u, openClosed = 0u;
    for (const UINT key : {UINT{VK_SPACE}, UINT{VK_RETURN}})
    {
        if (combo->IsPopupOpen())
            Require(combo->OnKeyDown(host, VK_F4, 0u) && ! combo->IsPopupOpen(), "F4 closes the list");
        closedHandled += combo->OnKeyDown(host, key, kModifierAlt) ? 1u : 0u;
        closedOpened += combo->IsPopupOpen() ? 1u : 0u;
        if (! combo->IsPopupOpen())
            Require(combo->OnKeyDown(host, VK_F4, 0u) && combo->IsPopupOpen(), "F4 opens the list");
        openHandled += combo->OnKeyDown(host, key, kModifierAlt) ? 1u : 0u;
        openClosed += combo->IsPopupOpen() ? 0u : 1u;
    }
    std::cout << std::format("    Space and Enter with Alt held: handled {} of 2 with the list closed (opened it {}), {} of 2 with it open (closed it {})\n",
                             closedHandled,
                             closedOpened,
                             openHandled,
                             openClosed);
    Require(closedHandled == 0u && closedOpened == 0u, "a closed ComboBox leaves Alt+Space and Alt+Enter: its list stays closed");
    Require(openHandled == 0u && openClosed == 0u, "an open ComboBox leaves Alt+Space and Alt+Enter: its list stays open");

    // Through the host, as the window's own message: the press the focused box leaves is reported not handled.
    for (const WPARAM key : {WPARAM{VK_SPACE}, WPARAM{VK_RETURN}})
    {
        Require(combo->OnKeyDown(host, VK_F4, 0u) && ! combo->IsPopupOpen(), "F4 closes the list");
        bool handled = true;
        static_cast<void>(host.HandleMessage(nullptr, WM_SYSKEYDOWN, key, 0, handled));
        Require(! handled && ! combo->IsPopupOpen(), "the host reports Alt+Space and Alt+Enter on a focused ComboBox as not handled");
        Require(combo->OnKeyDown(host, VK_F4, 0u) && combo->IsPopupOpen(), "F4 opens the list");
    }

    // The drop-down keys with Alt held stay the box's.
    Require(combo->OnKeyDown(host, VK_UP, kModifierAlt) && ! combo->IsPopupOpen(), "Alt+Up closes the list");
    Require(combo->OnKeyDown(host, VK_DOWN, kModifierAlt) && combo->IsPopupOpen(), "Alt+Down opens the list");
    Require(combo->OnKeyDown(host, VK_UP, kModifierAlt) && ! combo->IsPopupOpen(), "Alt+Up closes it again");

    // Without Alt, Space and Enter open and close the list as before; Ctrl and Shift change nothing.
    Require(combo->OnKeyDown(host, VK_SPACE, 0u) && combo->IsPopupOpen(), "Space opens the list");
    Require(combo->OnKeyDown(host, VK_RETURN, MK_CONTROL) && ! combo->IsPopupOpen(), "Ctrl+Enter closes it");
    Require(combo->OnKeyDown(host, VK_SPACE, MK_SHIFT) && combo->IsPopupOpen(), "Shift+Space opens it");
    Require(combo->OnKeyDown(host, VK_RETURN, 0u) && ! combo->IsPopupOpen(), "Enter closes it");
}

// Alt+F4 is the system's (it closes the window): a ComboBox opens and closes its list at F4 only while Alt is not held, editable
// or not, list open or closed, and the host reports the press on a focused box as not handled, so the window procedure passes
// it on. AltGr (Ctrl+Alt) is left alone the same way; Ctrl and Shift change nothing.
void TestComboBoxLeavesAltF4ToTheSystem()
{
    using namespace DxUi;

    WindowHost host;
    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetBounds(D2D1::RectF(0.0f, 0.0f, 120.0f, 28.0f));
    combo->SetItems({ComboBox::Item{L"one", L"One"}, ComboBox::Item{L"two", L"Two"}});
    host.SetRoot(std::move(root));
    host.SetFocusControl(combo);

    // Counted for every case before anything is required, so a run on the code before the correction names each.
    size_t handled = 0u, toggled = 0u, hostHandled = 0u, hostToggled = 0u;
    for (const bool editable : {false, true})
    {
        combo->SetEditable(editable);
        for (const bool open : {false, true})
        {
            const auto restore = [&]()
            {
                if (combo->IsPopupOpen() != open)
                    Require(combo->OnKeyDown(host, VK_F4, 0u) && combo->IsPopupOpen() == open, "F4 without Alt opens and closes the list");
            };
            restore();
            for (const UINT modifiers : {UINT{kModifierAlt}, UINT{kModifierAlt | MK_CONTROL}, UINT{kModifierAlt | MK_SHIFT}})
            {
                handled += combo->OnKeyDown(host, VK_F4, modifiers) ? 1u : 0u;
                toggled += combo->IsPopupOpen() != open ? 1u : 0u;
                restore();
            }
            if (! open)
            {
                // Through the host, as the window's own message (a system key press carries Alt).
                bool viaHost = true;
                static_cast<void>(host.HandleMessage(nullptr, WM_SYSKEYDOWN, VK_F4, 0, viaHost));
                hostHandled += viaHost ? 1u : 0u;
                hostToggled += combo->IsPopupOpen() != open ? 1u : 0u;
                restore();
            }
        }
    }
    std::cout << std::format("    F4 with Alt held: handled {} of 12 presses (the list toggled {} times); through the host {} of 2 handled (toggled {})\n",
                             handled,
                             toggled,
                             hostHandled,
                             hostToggled);
    Require(handled == 0u && toggled == 0u, "a ComboBox leaves F4 pressed with Alt held: its list neither opens nor closes");
    Require(hostHandled == 0u && hostToggled == 0u, "the host reports Alt+F4 on a focused ComboBox as not handled");

    // Without Alt, F4 opens and closes the list as before; Ctrl and Shift change nothing.
    if (combo->IsPopupOpen())
        Require(combo->OnKeyDown(host, VK_F4, 0u), "F4 closes the list");
    Require(combo->OnKeyDown(host, VK_F4, 0u) && combo->IsPopupOpen(), "F4 opens the list");
    Require(combo->OnKeyDown(host, VK_F4, MK_CONTROL) && ! combo->IsPopupOpen(), "Ctrl+F4 closes it");
    Require(combo->OnKeyDown(host, VK_F4, MK_SHIFT) && combo->IsPopupOpen(), "Shift+F4 opens it");
    Require(combo->OnKeyDown(host, VK_F4, 0u) && ! combo->IsPopupOpen(), "F4 closes it");
}

void TestComboBoxSecondClickTogglesPopupClosed()
{
    using namespace DxUi;

    WindowHost host;
    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));
    combo->SetItems({ComboBox::Item{L"one", L"One"}, ComboBox::Item{L"two", L"Two"}});

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 120.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(172, 12), handled));
    Require(handled, "first combo click handled");
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(172, 12), handled));
    Require(combo->GetHitBounds().bottom > combo->GetBounds().bottom, "first combo click opens popup");

    handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(172, 12), handled));
    Require(handled, "second combo click handled");
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(172, 12), handled));
    Require(combo->GetHitBounds().bottom == combo->GetBounds().bottom, "second combo click closes popup");
}

// Drives the attached-host combo popup entirely through delivered host messages
// (PostHost* helpers). The ComboBox dropdown is an in-host overlay rather than a
// separate top-level window, so production routes hover/click/light-dismiss purely
// from the delivered message point -- no live cursor injection is required, which
// keeps this test from warping the interactive user's cursor or stealing foreground.
void TestAttachedComboBoxSentMouseHoverAndOutsideDismiss()
{
    using namespace DxUi;

    AttachedHostWindow window;
    Require(SetWindowPos(window.Hwnd(), nullptr, 120, 120, 360, 260, SWP_NOZORDER | SWP_NOACTIVATE) != FALSE,
            "attached combo pointer window can be placed on-screen");
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);

    auto root         = std::make_unique<Panel>();
    auto* combo       = root->AddChild<ComboBox>();
    auto* pointerSink = root->AddChild<PointerSinkControl>();
    combo->SetBounds(D2D1::RectF(24.0f, 24.0f, 216.0f, 56.0f));
    combo->SetItems({
        ComboBox::Item{L"one", L"One"},
        ComboBox::Item{L"two", L"Two"},
        ComboBox::Item{L"three", L"Three"},
    });
    pointerSink->SetBounds(D2D1::RectF(244.0f, 24.0f, 336.0f, 88.0f));

    window.Host().SetRoot(std::move(root));
    static_cast<Panel*>(window.Host().GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 260.0f));
    window.PumpMessages();

    const POINT openPoint = window.Host().DipPointToScreenPoint(D2D1::Point2F(208.0f, 40.0f));
    Require(PostHostLeftClickForComboSuite(window.Hwnd(), openPoint), "combo click sends a host button sequence");
    const bool popupOpened = PumpComboSuiteMessagesUntil(window, 500u, [&]() noexcept { return combo->DebugIsPopupOpen(); });
    Require(popupOpened, "combo click opens the popup through the attached host message pump");

    const D2D1_RECT_F secondPopupItemRect = combo->DebugGetPopupItemRect(1u, &window.Host());
    RequireRectHasArea(secondPopupItemRect, "combo popup exposes the second popup item geometry");
    const D2D1_POINT_2F secondPopupItemCenter =
        D2D1::Point2F((secondPopupItemRect.left + secondPopupItemRect.right) * 0.5f, (secondPopupItemRect.top + secondPopupItemRect.bottom) * 0.5f);
    Require(combo->OnMouseMove(window.Host(), secondPopupItemCenter, 0), "combo popup hover move over the second item is handled");
    window.PumpMessages();
    Require(combo->DebugGetHoveredPopupIndex().has_value() && combo->DebugGetHoveredPopupIndex().value() == 1u,
            "combo popup hover updates the hovered index to the second item from the delivered point");

    const POINT outsidePoint = window.Host().DipPointToScreenPoint(D2D1::Point2F(288.0f, 56.0f));
    Require(PostHostLeftClickForComboSuite(window.Hwnd(), outsidePoint), "outside combo click sends a host button sequence");
    const bool popupClosed = PumpComboSuiteMessagesUntil(window, 500u, [&]() noexcept { return ! combo->DebugIsPopupOpen(); });
    Require(popupClosed, "outside click light-dismisses the combo popup even when the click lands on a handled non-focusable control");
    Require(pointerSink->MouseDownCount() == 1u, "combo outside click reaches the underlying sink after dismissing the popup");
}

void TestComboBoxPopupOverlayBlocksUnderlyingHover()
{
    using namespace DxUi;

    WindowHost host;
    TrackingControlState underlyingState;
    auto root        = std::make_unique<Panel>();
    auto* combo      = root->AddChild<ComboBox>();
    auto* underlying = root->AddChild<TrackingControl>(underlyingState);
    combo->SetBounds(D2D1::RectF(12.0f, 0.0f, 192.0f, 28.0f));
    underlying->SetBounds(D2D1::RectF(0.0f, 30.0f, 220.0f, 120.0f));
    combo->SetItems({ComboBox::Item{L"one", L"One"}, ComboBox::Item{L"two", L"Two"}, ComboBox::Item{L"three", L"Three"}});

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 180.0f));
    host.SetFocusControl(combo);
    Require(combo->OnKeyDown(host, VK_RETURN, 0), "combo enter opens popup for overlay hover test");

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, 0, MAKELPARAM(48, 50), handled));
    Require(handled, "popup hover move handled");
    Require(combo->IsHovered(), "open combo owns hovered state above overlapping sibling content");
    Require(underlyingState.hoverEnterCount == 0u, "underlying control does not receive hover while combo popup is open above it");
    Require(underlyingState.mouseMoveCount == 0u, "underlying control does not receive popup hover mouse moves");
}

void TestComboBoxPopupOverlayBlocksUnderlyingClick()
{
    using namespace DxUi;

    WindowHost host;
    TrackingControlState underlyingState;
    auto root        = std::make_unique<Panel>();
    auto* combo      = root->AddChild<ComboBox>();
    auto* underlying = root->AddChild<TrackingControl>(underlyingState);
    combo->SetBounds(D2D1::RectF(12.0f, 0.0f, 192.0f, 28.0f));
    underlying->SetBounds(D2D1::RectF(0.0f, 30.0f, 220.0f, 120.0f));
    combo->SetItems({ComboBox::Item{L"one", L"One"}, ComboBox::Item{L"two", L"Two"}, ComboBox::Item{L"three", L"Three"}});

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 180.0f));
    host.SetFocusControl(combo);
    Require(combo->OnKeyDown(host, VK_RETURN, 0), "combo enter opens popup for overlay click test");

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(48, 78), handled));
    Require(handled, "popup click handled");
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(48, 78), handled));

    Require(combo->GetSelectedIndex().has_value(), "popup click selects a combo item");
    Require(combo->GetSelectedIndex().value() == 1u, "popup click selects the visible item above the overlapping sibling");
    Require(host.GetFocusControl() == combo, "popup click keeps focus on the combo rather than the overlapping sibling");
    Require(underlyingState.mouseDownCount == 0u, "underlying control does not receive mouse down through the popup");
    Require(underlyingState.mouseUpCount == 0u, "underlying control does not receive mouse up through the popup");
    Require(underlyingState.focusGainCount == 0u, "underlying control does not steal focus through the popup");
}

void TestComboBoxPopupInsideScrolledPanelUsesViewportCoordinates()
{
    using namespace DxUi;

    WindowHost host;
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_SIZE, 0, MAKELPARAM(420, 220), handled));
    Require(handled, "host size update handled for scrolled combo popup test");

    auto root                = std::make_unique<Panel>();
    auto* scroll             = root->AddChild<ScrollPanel>();
    auto* wrapper            = scroll->AddChild<Panel>();
    auto* combo              = wrapper->AddChild<ComboBox>();
    const float scrollOffset = 220.0f;
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 420.0f, 220.0f));
    scroll->SetContentHeight(720.0f);
    scroll->SetScrollOffset(scrollOffset);
    wrapper->SetBounds(D2D1::RectF(0.0f, 0.0f, 420.0f, 720.0f));
    combo->SetBounds(D2D1::RectF(260.0f, 300.0f, 404.0f, 328.0f));
    combo->SetItems({
        ComboBox::Item{L"custom", L"Custom"},
        ComboBox::Item{L"errors", L"Errors only"},
        ComboBox::Item{L"warnings", L"Errors and warnings"},
        ComboBox::Item{L"all", L"All types"},
    });
    combo->SetSelectedIndex(0u);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 420.0f, 220.0f));

    const D2D1_RECT_F comboBounds = combo->GetBounds();
    const LONG openX              = static_cast<LONG>(comboBounds.right - 10.0f);
    const LONG openY              = static_cast<LONG>(((comboBounds.top + comboBounds.bottom) * 0.5f) - scroll->GetScrollOffset());
    handled                       = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(openX, openY), handled));
    Require(handled, "combo field click inside scrolled panel is handled");
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(openX, openY), handled));
    Require(combo->DebugIsPopupOpen(), "combo popup opens from a scrolled panel field");

    const D2D1_RECT_F popupBounds     = combo->DebugGetPopupBounds();
    const float comboBottomInViewport = comboBounds.bottom - scroll->GetScrollOffset();
    const float popupTopInViewport    = popupBounds.top - scroll->GetScrollOffset();
    Require(popupTopInViewport >= comboBottomInViewport && popupTopInViewport <= (comboBottomInViewport + 8.0f),
            "scrolled combo popup placement uses viewport space and opens adjacent to the visible field when there is room below");

    const D2D1_RECT_F secondPopupItemRect = combo->DebugGetPopupItemRect(1u, &host);
    RequireRectHasArea(secondPopupItemRect, "scrolled combo popup exposes second-row geometry");
    const LONG popupX = static_cast<LONG>((secondPopupItemRect.left + secondPopupItemRect.right) * 0.5f);
    const LONG popupY = static_cast<LONG>(((secondPopupItemRect.top + secondPopupItemRect.bottom) * 0.5f) - scroll->GetScrollOffset());
    handled           = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(popupX, popupY), handled));
    Require(handled, "combo popup row click inside a scrolled panel is handled at the visual position");
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(popupX, popupY), handled));

    Require(combo->GetSelectedIndex().has_value() && combo->GetSelectedIndex().value() == 1u,
            "scrolled combo popup selects the row clicked at the visual popup position");
}

void TestScrollPanelPaintsOverlaysInScrolledViewportCoordinates()
{
    using namespace DxUi;

    AttachedHostWindow window;
    auto root    = std::make_unique<Panel>();
    auto* scroll = root->AddChild<ScrollPanel>();
    auto* probe  = scroll->AddChild<OverlayPaintProbeControl>();
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 180.0f));
    scroll->SetContentHeight(480.0f);
    scroll->SetScrollOffset(120.0f);
    probe->SetBounds(D2D1::RectF(40.0f, 150.0f, 160.0f, 176.0f));

    window.Host().SetRoot(std::move(root));
    static_cast<Panel*>(window.Host().GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 180.0f));

    const WindowHostBitmapCapture capture = CaptureAttachedHostWindowBitmapForComboSuite(window, "scroll panel overlay paint transform capture succeeds");
    const uint32_t visualPixel            = GetCapturePixelBgra(capture, 60u, 42u);
    const uint32_t rawPixel               = GetCapturePixelBgra(capture, 60u, 162u);
    const auto isRedPixel                 = [](uint32_t bgra) noexcept
    {
        const uint8_t blue  = static_cast<uint8_t>((bgra >> 0u) & 0xFFu);
        const uint8_t green = static_cast<uint8_t>((bgra >> 8u) & 0xFFu);
        const uint8_t red   = static_cast<uint8_t>((bgra >> 16u) & 0xFFu);
        return red > 180u && green < 80u && blue < 80u;
    };

    Require(isRedPixel(visualPixel), "scroll panel paints child overlays at the scrolled visual position");
    Require(! isRedPixel(rawPixel), "scroll panel does not paint child overlays at the unscrolled content position");
}

void TestAttachedComboBoxPopupMouseLeaveRestoresKeyboardHighlightedItem()
{
    using namespace DxUi;

    WindowHost host;
    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetBounds(D2D1::RectF(12.0f, 12.0f, 192.0f, 40.0f));
    combo->SetItems({
        ComboBox::Item{L"one", L"One"},
        ComboBox::Item{L"two", L"Two"},
        ComboBox::Item{L"three", L"Three"},
        ComboBox::Item{L"four", L"Four"},
    });
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(172, 24), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(172, 24), handled));
    Require(combo->GetHitBounds().bottom > combo->GetBounds().bottom, "attached combo popup opens before keyboard highlight restore test");

    Require(combo->OnKeyDown(host, VK_DOWN, 0), "attached combo popup handles keyboard down while open");
    Require(combo->GetSelectedIndex().has_value() && combo->GetSelectedIndex().value() == 1u, "attached combo popup keyboard down updates the selected row");
    Require(combo->DebugGetHoveredPopupIndex().has_value() && combo->DebugGetHoveredPopupIndex().value() == 1u,
            "attached combo popup keyboard down highlights the second popup row");
    const size_t keyboardHighlightedPopupIndex = combo->DebugGetHoveredPopupIndex().value();

    const D2D1_RECT_F thirdPopupItemRect = combo->DebugGetPopupItemRect(2u, &host);
    RequireRectHasArea(thirdPopupItemRect, "attached combo popup exposes third-row geometry for keyboard highlight restore");
    const D2D1_POINT_2F thirdRowHoverPoint = D2D1::Point2F(thirdPopupItemRect.left + ((thirdPopupItemRect.right - thirdPopupItemRect.left) * 0.35f),
                                                           (thirdPopupItemRect.top + thirdPopupItemRect.bottom) * 0.5f);

    Require(combo->OnMouseMove(host, thirdRowHoverPoint, 0), "attached combo popup handles pointer hover over a different row");
    Require(combo->DebugGetHoveredPopupIndex().has_value() && combo->DebugGetHoveredPopupIndex().value() == 2u,
            "attached combo popup pointer hover temporarily overrides the keyboard-highlighted row");

#ifdef _DEBUG
    const uint64_t invalidateCountBeforeMouseLeave = host.DebugGetInvalidateCount();
#endif

    Require(combo->OnMouseLeave(host), "attached combo popup handles mouse leave while the popup is open");
    Require(combo->DebugGetHoveredPopupIndex().has_value() && combo->DebugGetHoveredPopupIndex().value() == keyboardHighlightedPopupIndex,
            "attached combo popup mouse leave restores the keyboard-highlighted row");
    Require(combo->GetSelectedIndex().has_value() && combo->GetSelectedIndex().value() == keyboardHighlightedPopupIndex,
            "attached combo popup mouse leave preserves the keyboard-selected row");

#ifdef _DEBUG
    Require(host.DebugGetInvalidateCount() > invalidateCountBeforeMouseLeave,
            "attached combo popup mouse leave invalidates when it restores the keyboard-highlighted row");
    // Render count not asserted: headless WindowHost has no WM_PAINT loop,
    // so Render() is never invoked.  The invalidate-count check above proves
    // the control requests a repaint; actual rendering is platform-level.
#endif
}

void TestComboBoxPopupFlipsAboveWhenBelowSpaceIsInsufficient()
{
    using namespace DxUi;

    WindowHost host;
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_SIZE, 0, MAKELPARAM(200, 120), handled));
    Require(handled, "host size update handled for popup placement test");

    ComboBox combo;
    combo.SetBounds(D2D1::RectF(10.0f, 90.0f, 190.0f, 118.0f));
    combo.SetItems({ComboBox::Item{L"one", L"One"}, ComboBox::Item{L"two", L"Two"}, ComboBox::Item{L"three", L"Three"}, ComboBox::Item{L"four", L"Four"}});

    Require(combo.OnMouseDown(host, D2D1::Point2F(182.0f, 104.0f), false, 0), "combo opens for flipped popup test");
    Require(combo.GetHitBounds().top < combo.GetBounds().top, "popup extends hit bounds above combo near bottom edge");
    const D2D1_RECT_F secondPopupItemRect = combo.DebugGetPopupItemRect(1u, &host);
    RequireRectHasArea(secondPopupItemRect, "flipped popup exposes second-row geometry under shared menu metrics");
    const D2D1_POINT_2F secondPopupItemPoint =
        D2D1::Point2F((secondPopupItemRect.left + secondPopupItemRect.right) * 0.5f, (secondPopupItemRect.top + secondPopupItemRect.bottom) * 0.5f);
    Require(combo.OnMouseDown(host, secondPopupItemPoint, false, 0), "click inside flipped popup is handled");
    Require(combo.GetSelectedIndex().has_value() && combo.GetSelectedIndex().value() == 1u, "flipped popup hit-testing selects row above combo");
}

void TestAttachedComboBoxFlippedPopupItemRectsStayInsidePopupBounds()
{
    using namespace DxUi;

    WindowHost host;
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_SIZE, 0, MAKELPARAM(320, 200), handled));
    Require(handled, "host size update handled for attached flipped combo popup geometry test");

    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetItems({ComboBox::Item{L"one", L"One"}, ComboBox::Item{L"two", L"Two"}, ComboBox::Item{L"three", L"Three"}, ComboBox::Item{L"four", L"Four"}});
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));

    const D2D1_RECT_F clientBounds = host.GetClientBoundsDip();
    combo->SetBounds(D2D1::RectF(10.0f, clientBounds.bottom - 30.0f, clientBounds.right - 10.0f, clientBounds.bottom - 2.0f));
    host.Invalidate();

    const D2D1_RECT_F comboBounds = combo->GetBounds();
    const LONG comboDropX         = static_cast<LONG>(comboBounds.right - 8.0f);
    const LONG comboCenterY       = static_cast<LONG>((comboBounds.top + comboBounds.bottom) * 0.5f);
    handled                       = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(comboDropX, comboCenterY), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(comboDropX, comboCenterY), handled));

    const D2D1_RECT_F popupBounds         = combo->DebugGetPopupBounds();
    const D2D1_RECT_F firstPopupItemRect  = combo->DebugGetPopupItemRect(0u, &host);
    const D2D1_RECT_F secondPopupItemRect = combo->DebugGetPopupItemRect(1u, &host);
    RequireRectHasArea(popupBounds, "attached flipped combo popup exposes popup bounds");
    RequireRectHasArea(firstPopupItemRect, "attached flipped combo popup exposes first-row geometry");
    RequireRectHasArea(secondPopupItemRect, "attached flipped combo popup exposes second-row geometry");
    Require(popupBounds.bottom <= combo->GetBounds().top, "attached flipped combo popup stays above the combo near the bottom edge");
    Require(firstPopupItemRect.top >= popupBounds.top && firstPopupItemRect.bottom <= popupBounds.bottom,
            "attached flipped combo first-row geometry stays inside the popup bounds");
    Require(secondPopupItemRect.top >= popupBounds.top && secondPopupItemRect.bottom <= popupBounds.bottom,
            "attached flipped combo second-row geometry stays inside the popup bounds");
    Require(firstPopupItemRect.bottom <= combo->GetBounds().top, "attached flipped combo first-row geometry stays above the combo field");
}

void TestComboBoxPageDownUsesClampedVisiblePopupRows()
{
    using namespace DxUi;

    WindowHost host;
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_SIZE, 0, MAKELPARAM(200, 120), handled));
    Require(handled, "host size update handled for paged popup placement test");

    ComboBox combo;
    combo.SetBounds(D2D1::RectF(10.0f, 90.0f, 190.0f, 118.0f));
    std::vector<ComboBox::Item> items;
    for (size_t index = 0; index < 12u; ++index)
    {
        items.push_back(ComboBox::Item{std::format(L"value{:02}", index), std::format(L"Item {:02}", index)});
    }
    combo.SetItems(std::move(items));

    Require(combo.OnMouseDown(host, D2D1::Point2F(182.0f, 104.0f), false, 0), "combo opens for constrained page-down test");
    size_t visibleRowCount = 0u;
    for (size_t index = 0u; index < 12u; ++index)
    {
        const D2D1_RECT_F itemRect = combo.DebugGetPopupItemRect(index, &host);
        if (itemRect.right > itemRect.left && itemRect.bottom > itemRect.top)
        {
            ++visibleRowCount;
        }
    }
    Require(visibleRowCount > 0u, "constrained popup exposes at least one visible row for page-down stepping");
    Require(combo.OnKeyDown(host, VK_NEXT, 0), "page down handled for constrained popup");
    Require(combo.GetSelectedIndex().has_value() && combo.GetSelectedIndex().value() == std::min<size_t>(visibleRowCount, 11u),
            "page down advances by clamped visible popup rows");
}

void TestComboBoxPopupWidensForLongVisibleEntries()
{
    using namespace DxUi;

    WindowHost host;
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_SIZE, 0, MAKELPARAM(360, 180), handled));
    Require(handled, "host size update handled for popup width test");

    ComboBox combo;
    combo.SetBounds(D2D1::RectF(10.0f, 10.0f, 150.0f, 38.0f));
    combo.SetItems(
        {ComboBox::Item{L"short", L"Short"}, ComboBox::Item{L"very-long", L"Very long popup entry used to verify wider history dropdown hit-testing"}});

    Require(combo.OnMouseDown(host, D2D1::Point2F(142.0f, 24.0f), false, 0), "combo opens for widened popup test");

    const auto openBounds = combo.GetHitBounds();
    Require(openBounds.right > combo.GetBounds().right, "popup widens beyond combo width for long visible entries");
    Require(combo.OnMouseDown(host, D2D1::Point2F(openBounds.right - 6.0f, combo.GetBounds().bottom + 42.0f), false, 0),
            "click inside widened popup area is handled");
    Require(combo.GetSelectedIndex().has_value() && combo.GetSelectedIndex().value() == 1u, "widened popup hit-testing selects the long entry");
}

void TestComboBoxPopupWidthRemainsStableAcrossPopupScroll()
{
    using namespace DxUi;

    WindowHost host;
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_SIZE, 0, MAKELPARAM(360, 180), handled));
    Require(handled, "host size update handled for popup scroll width test");

    ComboBox combo;
    combo.SetBounds(D2D1::RectF(10.0f, 10.0f, 150.0f, 38.0f));
    std::vector<ComboBox::Item> items;
    items.push_back(ComboBox::Item{L"long-entry", L"Very long popup entry that must keep the dropdown width stable while scrolling"});
    for (size_t index = 0u; index < 16u; ++index)
    {
        items.push_back(ComboBox::Item{std::format(L"item-{:02}", index), std::format(L"Item {:02}", index)});
    }
    combo.SetItems(std::move(items));

    Require(combo.OnMouseDown(host, D2D1::Point2F(142.0f, 24.0f), false, 0), "combo opens for popup scroll width test");
    const auto openBounds    = combo.GetHitBounds();
    const float openWidthDip = openBounds.right - openBounds.left;

    Require(combo.OnKeyDown(host, VK_NEXT, 0), "combo handles page-down while popup is open");
    const auto scrolledBounds    = combo.GetHitBounds();
    const float scrolledWidthDip = scrolledBounds.right - scrolledBounds.left;

    RequireFloatNear(scrolledWidthDip, openWidthDip, 0.5f, "popup width remains stable after scrolling past the long entry");
}

void TestComboBoxPopupScrollbarPagesLongLists()
{
    using namespace DxUi;

    WindowHost host;
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_SIZE, 0, MAKELPARAM(220, 260), handled));
    Require(handled, "host size update handled for popup scrollbar test");

    ComboBox combo;
    combo.SetBounds(D2D1::RectF(10.0f, 10.0f, 170.0f, 38.0f));
    std::vector<ComboBox::Item> items;
    for (size_t index = 0; index < 12u; ++index)
    {
        items.push_back(ComboBox::Item{std::format(L"value{:02}", index), std::format(L"Item {:02}", index)});
    }
    combo.SetItems(std::move(items));

    Require(combo.OnMouseDown(host, D2D1::Point2F(162.0f, 24.0f), false, 0), "combo opens for popup scrollbar test");
    const auto openBounds = combo.GetHitBounds();
    Require(openBounds.right > combo.GetBounds().right, "popup scrollbar expands hit bounds beyond the combo width");
    size_t visibleRowCount = 0u;
    for (size_t index = 0u; index < 12u; ++index)
    {
        const D2D1_RECT_F itemRect = combo.DebugGetPopupItemRect(index, &host);
        if (itemRect.right > itemRect.left && itemRect.bottom > itemRect.top)
        {
            ++visibleRowCount;
        }
    }
    Require(visibleRowCount > 0u && visibleRowCount < 12u, "popup scrollbar test resolves a partially visible viewport");
    Require(combo.OnMouseDown(host, D2D1::Point2F(openBounds.right - 4.0f, combo.GetBounds().bottom + 176.0f), false, 0),
            "popup scrollbar track click is handled");
    Require(combo.OnMouseDown(host, D2D1::Point2F(20.0f, combo.GetBounds().bottom + 14.0f), false, 0),
            "click first visible row after scrollbar paging is handled");
    Require(combo.GetSelectedIndex().has_value() && combo.GetSelectedIndex().value() == (12u - visibleRowCount),
            "popup scrollbar track paging reveals later rows");
}

void TestComboBoxPopupScrollbarThumbGutterDragThroughWindowHost()
{
    using namespace DxUi;

    WindowHost host;
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_SIZE, 0, MAKELPARAM(220, 260), handled));
    Require(handled, "host size update handled for combo thumb gutter drag");

    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetBounds(D2D1::RectF(10.0f, 10.0f, 170.0f, 38.0f));
    std::vector<ComboBox::Item> items;
    for (size_t index = 0; index < 20u; ++index)
    {
        items.push_back(ComboBox::Item{std::format(L"value{:02}", index), std::format(L"Item {:02}", index)});
    }
    combo->SetItems(std::move(items));

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 260.0f));

    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(162, 24), handled));
    Require(handled, "combo opens for popup thumb gutter drag");

    const D2D1_RECT_F popup = combo->DebugGetPopupBounds();
    RequireRectHasArea(popup, "combo popup exposes geometry for thumb gutter drag");

    const LONG gutterX = static_cast<LONG>(popup.right - 11.0f);
    const LONG gutterY = static_cast<LONG>(popup.top + 5.0f);
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(gutterX, gutterY), handled));
    Require(handled, "combo popup handles scrollbar thumb gutter mouse-down as a drag");

    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(gutterX, gutterY + 48), handled));
    Require(handled, "combo popup handles captured scrollbar thumb gutter mouse-move");
    const D2D1_RECT_F firstItemRect = combo->DebugGetPopupItemRect(0u, &host);
    Require(firstItemRect.right <= firstItemRect.left || firstItemRect.bottom <= firstItemRect.top,
            "combo popup thumb gutter drag scrolls past the first item");

    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(gutterX, gutterY + 48), handled));
    Require(handled, "combo popup handles captured scrollbar thumb gutter mouse-up");
}

void TestComboBoxPopupCapsVisibleItemsAndScrolls()
{
    using namespace DxUi;

    WindowHost host;
    ComboBox combo;
    combo.SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

    std::vector<ComboBox::Item> items;
    for (size_t index = 0; index < 12u; ++index)
    {
        items.push_back(ComboBox::Item{std::wstring(1u, static_cast<wchar_t>(L'a' + index)), std::format(L"Item {:02}", index)});
    }
    combo.SetItems(std::move(items));

    Require(combo.OnMouseDown(host, D2D1::Point2F(172.0f, 12.0f), false, 0), "long combo popup opens");
    const auto openBounds = combo.GetHitBounds();
    Require(openBounds.bottom < 28.0f + 2.0f + 8.0f + (24.0f * 12.0f), "long combo popup height is capped");

    const D2D1_POINT_2F firstVisibleItemPoint = D2D1::Point2F(16.0f, 42.0f);
    // A notch scrolls the user's wheel lines in items (W5.7): one line per notch here, whatever the runner's setting.
    ApplyWheelScrollLinesForTest(host, 1u);
    const auto restoreLines = wil::scope_exit([&] { ApplyWheelScrollLinesForTest(host, std::nullopt); });
    Require(combo.OnMouseWheel(host, firstVisibleItemPoint, -static_cast<float>(WHEEL_DELTA), 0), "mouse wheel scrolls open combo popup");
    Require(combo.OnMouseWheel(host, firstVisibleItemPoint, -static_cast<float>(WHEEL_DELTA), 0), "second wheel scrolls open combo popup");
    Require(combo.OnMouseWheel(host, firstVisibleItemPoint, -static_cast<float>(WHEEL_DELTA), 0), "third wheel scrolls open combo popup");
    Require(combo.OnMouseDown(host, firstVisibleItemPoint, false, 0), "click selects first visible item after scrolling");
    Require(combo.GetSelectedIndex().has_value() && combo.GetSelectedIndex().value() == 3u, "scrolling changes which popup item is selected");
}

// W5.7: an open popup scrolls the user's wheel lines per notch, in items, and a fraction of a notch waits for the rest
// (a precision touchpad's small deltas add up to the notches they make).
void TestComboBoxPopupWheelScrollsTheUsersLinesAndAccumulatesFractions()
{
    using namespace DxUi;

    WindowHost host;
    ComboBox combo;
    combo.SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));
    std::vector<ComboBox::Item> items;
    for (size_t index = 0; index < 20u; ++index)
        items.push_back(ComboBox::Item{std::format(L"v{}", index), std::format(L"Item {:02}", index)});
    combo.SetItems(std::move(items));
    Require(combo.OnMouseDown(host, D2D1::Point2F(172.0f, 12.0f), false, 0), "the long combo popup opens");

    const D2D1_POINT_2F firstVisibleItemPoint = D2D1::Point2F(16.0f, 42.0f);
    ApplyWheelScrollLinesForTest(host, 3u);
    const auto restoreLines = wil::scope_exit([&] { ApplyWheelScrollLinesForTest(host, std::nullopt); });
    static_cast<void>(combo.OnMouseWheel(host, firstVisibleItemPoint, -60.0f, 0));
    static_cast<void>(combo.OnMouseWheel(host, firstVisibleItemPoint, -60.0f, 0));
    Require(combo.OnMouseDown(host, firstVisibleItemPoint, false, 0), "a click selects the first visible item");
    Require(combo.GetSelectedIndex().value_or(0u) == 3u, "two half notches make one notch of three lines: three items scrolled");
}

// W5.7 review point 14: a precision touchpad keeps the granularity it had before the notches accumulated (one item for any
// delta, before W5.7): each item's share of a notch scrolls that item at once, so 40 units of a three-line notch move one item.
void TestComboBoxPopupTouchpadScrollsAnItemPerLineShare()
{
    using namespace DxUi;

    WindowHost host;
    ComboBox combo;
    combo.SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));
    std::vector<ComboBox::Item> items;
    for (size_t index = 0; index < 20u; ++index)
        items.push_back(ComboBox::Item{std::format(L"v{}", index), std::format(L"Item {:02}", index)});
    combo.SetItems(std::move(items));
    Require(combo.OnMouseDown(host, D2D1::Point2F(172.0f, 12.0f), false, 0), "the long combo popup opens");

    const D2D1_POINT_2F firstVisibleItemPoint = D2D1::Point2F(16.0f, 42.0f);
    ApplyWheelScrollLinesForTest(host, 3u);
    const auto restoreLines = wil::scope_exit([&] { ApplyWheelScrollLinesForTest(host, std::nullopt); });
    static_cast<void>(combo.OnMouseWheel(host, firstVisibleItemPoint, -40.0f, 0));
    Require(combo.OnMouseDown(host, firstVisibleItemPoint, false, 0), "a click selects the first visible item");
    Require(combo.GetSelectedIndex().value_or(0u) == 1u, "W5.7 review point 14: a third of a three-line notch scrolls one item at once");
}
void TestComboBoxTypeaheadSelectsMatchingItem()
{
    using namespace DxUi;

    WindowHost host;
    ComboBox combo;
    combo.SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));
    combo.SetItems(
        {ComboBox::Item{L"alpha", L"Alpha"}, ComboBox::Item{L"beta", L"Beta"}, ComboBox::Item{L"gamma", L"Gamma"}, ComboBox::Item{L"delta", L"Delta"}});

    Require(combo.OnChar(host, L'g', 0), "typeahead character handled");
    Require(combo.GetSelectedIndex().has_value() && combo.GetSelectedIndex().value() == 2u, "typeahead selects matching later item");
    Require(combo.GetSelectedValue() == L"gamma", "typeahead updates combo value");
}

void TestComboBoxEightItemsAllFitInDefaultPopup()
{
    using namespace DxUi;

    WindowHost host;
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_SIZE, 0, MAKELPARAM(200, 280), handled));

    ComboBox combo;
    combo.SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));
    // Exactly kComboBoxMaxVisibleItems = 8 items; all should fit without scrolling.
    combo.SetItems({ComboBox::Item{L"a", L"Alpha"},
                    ComboBox::Item{L"b", L"Beta"},
                    ComboBox::Item{L"c", L"Gamma"},
                    ComboBox::Item{L"d", L"Delta"},
                    ComboBox::Item{L"e", L"Epsilon"},
                    ComboBox::Item{L"f", L"Zeta"},
                    ComboBox::Item{L"g", L"Eta"},
                    ComboBox::Item{L"h", L"Theta"}});

    Require(combo.OnMouseDown(host, D2D1::Point2F(172.0f, 14.0f), false, 0), "8-item combo opens popup");
    const D2D1_RECT_F lastItemRect = combo.DebugGetPopupItemRect(7u, &host);
    RequireRectHasArea(lastItemRect, "last item of 8-item combo is visible without scrolling");
    Require(combo.OnMouseDown(host, D2D1::Point2F((lastItemRect.left + lastItemRect.right) * 0.5f, (lastItemRect.top + lastItemRect.bottom) * 0.5f), false, 0),
            "click on last item handled");
    Require(combo.GetSelectedIndex().has_value() && combo.GetSelectedIndex().value() == 7u,
            "last item of 8-item combo is directly clickable without scrolling");
}

void TestComboBoxSetMaxVisibleItemsAllowsLargerPopup()
{
    using namespace DxUi;

    WindowHost host;
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_SIZE, 0, MAKELPARAM(200, 320), handled));

    ComboBox combo;
    combo.SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));
    // 9 items — one more than the default cap of 8. Without SetMaxVisibleItems the 9th would be unreachable.
    combo.SetItems({ComboBox::Item{L"a", L"Alpha"},
                    ComboBox::Item{L"b", L"Beta"},
                    ComboBox::Item{L"c", L"Gamma"},
                    ComboBox::Item{L"d", L"Delta"},
                    ComboBox::Item{L"e", L"Epsilon"},
                    ComboBox::Item{L"f", L"Zeta"},
                    ComboBox::Item{L"g", L"Eta"},
                    ComboBox::Item{L"h", L"Theta"},
                    ComboBox::Item{L"i", L"Iota"}});
    combo.SetMaxVisibleItems(9u);

    Require(combo.OnMouseDown(host, D2D1::Point2F(172.0f, 14.0f), false, 0), "9-item combo opens popup");
    const D2D1_RECT_F lastItemRect = combo.DebugGetPopupItemRect(8u, &host);
    RequireRectHasArea(lastItemRect, "SetMaxVisibleItems(9) keeps the 9th item visible");
    Require(combo.OnMouseDown(host, D2D1::Point2F((lastItemRect.left + lastItemRect.right) * 0.5f, (lastItemRect.top + lastItemRect.bottom) * 0.5f), false, 0),
            "click on 9th item handled");
    Require(combo.GetSelectedIndex().has_value() && combo.GetSelectedIndex().value() == 8u, "SetMaxVisibleItems(9) makes the 9th item directly clickable");
}

void TestComboBoxTouchRowsKeepGeometryAndSelectionCoherent()
{
    using namespace DxUi;
    for (const Density density : {Density::Standard, Density::Compact})
    {
        WindowHost host;
        bool handled = false;
        static_cast<void>(host.HandleMessage(nullptr, WM_SIZE, 0, MAKELPARAM(200, 240), handled));
        ThemePalette theme = MakeDefaultThemePalette(false);
        theme.density      = density;
        host.SetTheme(theme);
        auto root   = std::make_unique<Panel>();
        auto* combo = root->AddChild<ComboBox>();
        combo->SetBounds(D2D1::RectF(4, 4, 196, 52));
        std::vector<ComboBox::Item> items;
        for (size_t i = 0; i < 12; ++i)
            items.push_back({std::to_wstring(i), std::format(L"Item {}", i)});
        combo->SetItems(std::move(items));
        host.SetRoot(std::move(root));
        combo->SetMinimumPopupItemHeight(48);
        Require(combo->OnMouseDown(host, D2D1::Point2F(160, 28), false, 0), "touch combo opens");
        const auto first  = combo->DebugGetPopupItemRect(0, &host);
        const auto second = combo->DebugGetPopupItemRect(1, &host);
        Require(first.bottom - first.top == 48 && second.top == first.bottom, "touch popup has contiguous 48-DIP rows in both densities");
        Require(combo->DebugGetPopupBounds().bottom <= 240, "touch rows stay within the available viewport");
        Require(combo->OnMouseMove(host, D2D1::Point2F(first.left + 10, first.bottom - 1), 0), "touch row bottom participates in hover");
        Require(combo->DebugGetHoveredPopupIndex() == 0, "paint and hover agree at the bottom of a touch row");
        Require(combo->OnMouseDown(host, D2D1::Point2F(first.left + 10, first.bottom - 1), false, 0), "touch row bottom selects");
        Require(combo->GetSelectedIndex() == 0, "touch hit test does not select a later row using the old default height");
        Require(combo->OnMouseDown(host, D2D1::Point2F(160, 28), false, 0), "touch combo reopens");
        // A notch scrolls the user's wheel lines in items (W5.7): one line per notch here, whatever the runner's setting.
        ApplyWheelScrollLinesForTest(host, 1u);
        const auto restoreLines = wil::scope_exit([&] { ApplyWheelScrollLinesForTest(host, std::nullopt); });
        Require(combo->OnMouseWheel(host, D2D1::Point2F(first.left + 10, first.top + 10), -static_cast<float>(WHEEL_DELTA), 0), "touch popup scrolls by row");
        const auto scrolled = combo->DebugGetPopupItemRect(1, &host);
        Require(scrolled.top == first.top && scrolled.bottom - scrolled.top == 48, "scrolled row retains touch geometry");
        Require(combo->OnMouseDown(host, D2D1::Point2F(scrolled.left + 10, scrolled.bottom - 1), false, 0), "scrolled touch row selects");
        Require(combo->GetSelectedIndex() == 1, "scroll selection maps to the visible touch row");
        Require(combo->OnMouseDown(host, D2D1::Point2F(160, 28), false, 0), "touch popup opens for keyboard");
        Require(combo->OnKeyDown(host, VK_END, 0), "keyboard reaches last touch row");
        const auto last = combo->DebugGetPopupItemRect(11, &host);
        Require(last.bottom - last.top == 48 && last.bottom <= 240, "keyboard scroll keeps last touch row fully visible");
        combo->SetMinimumPopupItemHeight(64);
        const auto enlarged = combo->DebugGetPopupItemRect(11, &host);
        Require(enlarged.bottom - enlarged.top == 64 && enlarged.bottom <= 240, "changing an open popup preserves selected row visibility");
        combo->SetMinimumPopupItemHeight(-1);
        combo->SetMinimumPopupItemHeight(std::numeric_limits<float>::infinity());
        combo->SetMinimumPopupItemHeight(std::numeric_limits<float>::quiet_NaN());
        combo->SetMinimumPopupItemHeight(4097);
        Require(combo->GetMinimumPopupItemHeight() == 64, "invalid touch minima do not poison layout");
        combo->SetMinimumPopupItemHeight(0);
        const auto normal = combo->DebugGetPopupItemRect(11, &host);
        Require(normal.bottom - normal.top < 48, "zero restores the existing theme density");
        combo->OnKeyDown(host, VK_ESCAPE, 0);
        combo->SetBounds(D2D1::RectF(4, 180, 196, 228));
        combo->SetMinimumPopupItemHeight(48);
        Require(combo->OnMouseDown(host, D2D1::Point2F(160, 204), false, 0), "bottom touch combo opens");
        const auto above = combo->DebugGetPopupItemRect(11, &host);
        Require(above.bottom <= 180 && above.top >= 0 && above.bottom - above.top == 48, "touch popup flips above and retains selected row");
    }
}

void TestComboBoxLocalizedNoMatchesRefreshesOpenPopup()
{
    using namespace DxUi;
    AttachedHostWindow window;
    auto theme          = MakeDefaultThemePalette(false);
    theme.reducedMotion = true;
    window.Host().SetTheme(theme);
    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetBounds(D2D1::RectF(8, 8, 108, 36));
    combo->SetEditable(true);
    combo->SetItems({{L"alpha", L"Alpha"}});
    combo->SetText(L"zzzz");
    size_t changed = 0;
    combo->SetOnTextChanged([&](std::wstring_view) { ++changed; });
    combo->SetOnSelectionChanged([&](size_t) { ++changed; });
    window.Host().SetRoot(std::move(root));
    Require(combo->OnMouseDown(window.Host(), D2D1::Point2F(102, 22), false, 0), "open unmatched editable popup");
    const auto english       = CaptureAttachedHostWindowBitmapForComboSuite(window, "capture default no-match text");
    const auto before        = combo->DebugGetPopupBounds();
    const auto selection     = combo->GetSelectedIndex();
    std::wstring translation = L"Aucun résultat correspondant à la recherche";
    combo->SetNoMatchesText(translation);
    translation.clear();
    Require(combo->GetNoMatchesText() == L"Aucun résultat correspondant à la recherche", "translation is owned by the control");
    WindowHostBitmapCapture french;
    Require(window.Host().DebugCaptureBitmap(french), "capture translated no-match text");
    const auto after = combo->DebugGetPopupBounds();
    Require(after.right - after.left > before.right - before.left, "open popup width is remeasured for the translated text");
    Require(CompareWindowHostBitmapCapturesForTest(french, english).differingPixels > 10, "translated no-match text reaches the rendered popup");
    Require(combo->IsPopupOpen() && combo->GetText() == L"zzzz" && combo->GetSelectedIndex() == selection && changed == 0,
            "language change preserves query, selection, popup and callbacks");
    combo->SetNoMatchesText({});
    WindowHostBitmapCapture restored;
    Require(window.Host().DebugCaptureBitmap(restored), "capture restored default no-match text");
    Require(combo->GetNoMatchesText() == L"No matches" && CompareWindowHostBitmapCapturesForTest(restored, english).differingPixels == 0,
            "empty override restores the default text and popup geometry");
}

void TestComboBoxCompactEditableTextRectPreservesInsetAndWidth()
{
    using namespace DxUi;

    WindowHost host;
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_SIZE, 0, MAKELPARAM(240, 80), handled));
    Require(handled, "compact editable combo host size update handled");

    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetVariant(ComboBoxVariant::Edit);
    combo->SetBounds(D2D1::RectF(12.0f, 12.0f, 204.0f, 40.0f));
    combo->SetText(L"Compact mode");
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 80.0f));

    ThemePalette theme = MakeDefaultThemePalette(true);
    theme.density      = Density::Compact;
    host.SetTheme(theme);

    const D2D1_RECT_F comboBounds = combo->GetBounds();
    const D2D1_RECT_F textRect    = combo->DebugGetEditableTextRect();
    RequireRectHasArea(textRect, "compact editable combo exposes a usable text rect");
    Require(textRect.left >= comboBounds.left + 9.0f, "compact editable combo keeps a left inset for the visible text");
    Require(textRect.right <= comboBounds.right - 20.0f, "compact editable combo keeps clear space for the drop button");
    Require((textRect.right - textRect.left) >= 120.0f, "compact editable combo keeps a non-trivial compact text width");
    Require(textRect.top >= comboBounds.top + 2.0f, "compact editable combo keeps vertical inset above the text");
    Require(textRect.bottom <= comboBounds.bottom - 2.0f, "compact editable combo keeps vertical inset below the text");
}

void TestNativeEditableComboBoxEmojiUsesColorFontRendering()
{
    using namespace DxUi;

    AttachedHostWindow window;
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    constexpr std::wstring_view kFireEmoji = L"\xD83D\xDD25";
    std::wstring text                      = L"combo ";
    for (int index = 0; index < 10; ++index)
    {
        text.append(kFireEmoji);
    }

    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetEditable(true);
    combo->SetBounds(D2D1::RectF(20.0f, 20.0f, 520.0f, 64.0f));
    combo->SetText(text);
    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(combo);

    Require(window.Host().GetTextInputBackend() == TextInputBackend::Native, "native editable combo color-font test uses the native backend");
    Require(FindTextInputBridgeEdit(window.Hwnd()) == nullptr, "native editable combo color-font test does not create a bridge child");

    const WindowHostBitmapCapture capture = CaptureAttachedHostWindowBitmapForComboSuite(window, "native editable combo emoji color-font capture succeeds");
    const size_t warmPixels               = CountWarmSaturatedPixels(capture);
    EmitColorGlyphPixelCountForTest(L"native-editable-combo", capture, warmPixels);
    Require(warmPixels >= 24u, "native editable combo renders warm emoji color-font pixels");
}

void TestComboBoxCompactPopupItemTextRectPreservesInsetAndWidth()
{
    using namespace DxUi;

    WindowHost host;
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_SIZE, 0, MAKELPARAM(240, 180), handled));
    Require(handled, "compact combo popup host size update handled");

    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetBounds(D2D1::RectF(12.0f, 12.0f, 204.0f, 40.0f));
    combo->SetItems({ComboBox::Item{L"one", L"System"}, ComboBox::Item{L"two", L"On"}, ComboBox::Item{L"three", L"Off"}});
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 180.0f));

    ThemePalette theme = MakeDefaultThemePalette(true);
    theme.density      = Density::Compact;
    host.SetTheme(theme);

    handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, 0, MAKELPARAM(196, 26), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(196, 26), handled));

    const D2D1_RECT_F itemRect     = combo->DebugGetPopupItemRect(0u, &host);
    const D2D1_RECT_F itemTextRect = combo->DebugGetPopupItemTextRect(0u, &host);
    RequireRectHasArea(itemRect, "compact combo popup exposes first-row bounds");
    RequireRectHasArea(itemTextRect, "compact combo popup exposes first-row text bounds");
    Require(itemTextRect.left >= itemRect.left + 9.0f, "compact combo popup keeps left padding before item text");
    Require(itemTextRect.right <= itemRect.right - 7.0f, "compact combo popup keeps right padding after item text");
    Require((itemTextRect.right - itemTextRect.left) >= 60.0f, "compact combo popup keeps usable text width");
    Require((itemRect.bottom - itemRect.top) >= 23.0f, "compact combo popup matches the shared compact menu row height contract");
}

void TestComboBoxPopupUsesRoundSmallCornerRadius()
{
    using namespace DxUi;

    AttachedHostWindow window;
    ThemePalette theme    = MakeDefaultThemePalette(false);
    theme.overlayMaterial = OverlayMaterial::Solid;
    window.Host().SetTheme(theme);

    auto root      = std::make_unique<Panel>();
    auto* backdrop = root->AddChild<StripedBackdropControl>(10);
    auto* combo    = root->AddChild<ComboBox>();
    backdrop->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 200.0f));
    combo->SetBounds(D2D1::RectF(24.0f, 24.0f, 216.0f, 56.0f));
    combo->SetItems({
        ComboBox::Item{L"system", L"System"},
        ComboBox::Item{L"on", L"On"},
        ComboBox::Item{L"off", L"Off"},
    });
    combo->SetSelectedIndex(1u);
    window.Host().SetRoot(std::move(root));

    Require(combo->OnMouseDown(window.Host(), D2D1::Point2F(208.0f, 40.0f), false, 0), "combo popup opens for RoundSmall corner validation");
    const D2D1_RECT_F popupBounds = combo->DebugGetPopupBounds();
    RequireRectHasArea(popupBounds, "combo popup exposes popup bounds for RoundSmall corner validation");

    const WindowHostBitmapCapture capture =
        CaptureAttachedHostWindowBitmapForComboSuite(window, "combo popup RoundSmall corner validation captures the attached host");
    const UINT cornerX         = static_cast<UINT>((std::max)(0l, std::lround(popupBounds.left + 2.0f)));
    const UINT cornerY         = static_cast<UINT>((std::max)(0l, std::lround(popupBounds.top + 2.0f)));
    const UINT fillX           = cornerX;
    const UINT fillY           = static_cast<UINT>((std::max)(0l, std::lround(popupBounds.top + 14.0f)));
    const uint32_t cornerPixel = GetCapturePixelBgra(capture, cornerX, cornerY);
    const uint32_t fillPixel   = GetCapturePixelBgra(capture, fillX, fillY);
    Require(ComputeRgbDelta(cornerPixel, fillPixel) <= 72u,
            "combo popup keeps a RoundSmall-style near-corner body pixel instead of falling back to the older deeper top-left cutout");
}

void TestComboBoxRainbowPopupUsesAccentDerivedHighlight()
{
    using namespace DxUi;

    ThemeColors viewerTheme{.sizeBytes = sizeof(ThemeColors)};
    viewerTheme.backgroundArgb             = 0xFF101513u;
    viewerTheme.textArgb                   = 0xFFF4FBF6u;
    viewerTheme.selectionBackgroundArgb    = 0xFF225E36u;
    viewerTheme.selectionTextArgb          = 0xFFF8FFF9u;
    viewerTheme.accentArgb                 = 0xFF2EE861u;
    viewerTheme.alertErrorBackgroundArgb   = 0xFF5B1F25u;
    viewerTheme.alertErrorTextArgb         = 0xFFFFD7DAu;
    viewerTheme.alertWarningBackgroundArgb = 0xFF574413u;
    viewerTheme.alertWarningTextArgb       = 0xFFFFE2A3u;
    viewerTheme.alertInfoBackgroundArgb    = 0xFF1A3049u;
    viewerTheme.alertInfoTextArgb          = 0xFFD5E6FFu;
    viewerTheme.darkMode                   = TRUE;
    viewerTheme.highContrast               = FALSE;
    viewerTheme.rainbowMode                = TRUE;
    viewerTheme.darkBase                   = TRUE;

    const ThemePalette rainbowTheme        = MakeThemePalette(viewerTheme);
    const ComboBoxVisualStyle rainbowStyle = ResolveComboBoxVisualStyle(rainbowTheme, ComboBoxVariant::Window, true, false, true, true, true);

    RequireColorDifferent(
        rainbowStyle.popupActiveFill, rainbowTheme.selectionFill, "rainbow combo popup active row does not fall back to the ordinary selection fill");
    RequireColorDifferent(rainbowStyle.popupSelectedFill,
                          rainbowTheme.selectionInactiveFill,
                          "rainbow combo popup selected row does not fall back to the ordinary inactive selection fill");

    ThemePalette highContrastTheme              = rainbowTheme;
    highContrastTheme.highContrast              = true;
    const ComboBoxVisualStyle highContrastStyle = ResolveComboBoxVisualStyle(highContrastTheme, ComboBoxVariant::Window, true, false, true, true, true);
    RequireColorNear(
        highContrastStyle.popupActiveFill, highContrastTheme.selectionFill, "high-contrast combo popup active row falls back to the shared selection fill");
    RequireColorNear(highContrastStyle.popupSelectedFill,
                     highContrastTheme.selectionInactiveFill,
                     "high-contrast combo popup selected row falls back to the shared inactive selection fill");
}

// A combo box press, double click or context menu that focuses the combo box, given a focus callback that replaces every
// control, touches the destroyed combo box no further (AddressSanitizer catches one that does).
void TestComboBoxInputLeavesAComboBoxTheFocusCallbackDestroyed()
{
    using namespace DxUi;
    const auto add = [](bool editable)
    {
        return [editable](Panel& root)
        {
            auto* combo = root.AddChild<ComboBox>();
            combo->SetBounds(D2D1::RectF(0.0f, 40.0f, 240.0f, 72.0f));
            combo->SetItems({ComboBox::Item{L"one", L"One"}, ComboBox::Item{L"two", L"Two"}});
            combo->SetEditable(editable);
            return combo;
        };
    };
    const D2D1_POINT_2F text = D2D1::Point2F(40.0f, 56.0f);
    RequireFocusReplacementLeavesControlAlone(
        "ComboBox press", add(false), [&](WindowHost& host, Control& combo) { static_cast<void>(combo.OnMouseDown(host, text, false, 0u)); });
    RequireFocusReplacementLeavesControlAlone("editable ComboBox double click", add(true), [&](WindowHost& host, Control& combo) {
        static_cast<void>(combo.OnMouseDoubleClick(host, text, false, 0u));
    });
    RequireFocusReplacementLeavesControlAlone(
        "editable ComboBox context menu", add(true), [&](WindowHost& host, Control& combo) { static_cast<void>(combo.OnContextMenu(host, false, text)); });
}

void TestEditableComboBoxTextCallbackKeepsItsSnapshotDuringReentry()
{
    using namespace DxUi;

    WindowHost host;
    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetEditable(true);
    combo->SetText(L"a");
    host.SetRoot(std::move(root));
    std::wstring observed;
    combo->SetOnTextChanged([&](std::wstring_view text)
    {
        observed.assign(text);
        combo->SetText(L"reentered");
        observed.append(text);
    });

    const bool handled = combo->OnChar(host, L'b', 0u);

    Require(handled, "editable ComboBox handles the typed character");
    Require(observed == L"abab", "ComboBox callback argument remains valid when the callback changes its text");
}

void TestEditableComboBoxImportReportsWhenTextChangedDestroysComboBox()
{
    using namespace DxUi;
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class ImportComboBox final : public ComboBox
    {
    public:
        using ComboBox::ImportTextInputState;
    };
#pragma warning(pop)

    WindowHost host;
    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ImportComboBox>();
    combo->SetEditable(true);
    combo->SetText(L"before");
    host.SetRoot(std::move(root));
    combo->SetOnTextChanged([&](std::wstring_view) { host.SetRoot(std::make_unique<Panel>()); });
    TextInputState state;
    state.text       = L"after";
    state.caretIndex = state.text.size();

    const bool survived = combo->ImportTextInputState(host, state, true);

    Require(! survived, "editable ComboBox import reports when its text callback destroys it");
    Require(dynamic_cast<const Panel*>(host.GetRoot()) != nullptr, "editable ComboBox import leaves the replacement root installed");
}

void TestComboBoxSelectionStopsAfterSelectionChangedDestroysComboBox()
{
    using namespace DxUi;

    WindowHost host;
    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetItems({ComboBox::Item{L"alpha", L"Alpha"}, ComboBox::Item{L"beta", L"Beta"}});
    host.SetRoot(std::move(root));
    combo->SetOnSelectionChanged([&](size_t) { host.SetRoot(std::make_unique<Panel>()); });

    const bool handled = combo->OnChar(host, L'b', 0u);

    Require(handled, "ComboBox typeahead remains handled when selection destroys the control");
    Require(dynamic_cast<const Panel*>(host.GetRoot()) != nullptr, "ComboBox selection callback leaves the replacement root installed");
}

void TestComboBoxSubmissionCallbackCanTransferItsOwner()
{
    using namespace DxUi;
    WindowHost original;
    WindowHost replacement;
    auto root   = std::make_unique<Panel>();
    auto* panel = root.get();
    auto* combo = panel->AddChild<ComboBox>();
    combo->SetEditable(true);
    original.SetRoot(std::move(root));
    size_t notifications = 0u;
    combo->SetOnSubmitted([&]()
    {
        ++notifications;
        replacement.SetRoot(panel->TakeChild(0u));
    });
    Require(combo->OnKeyDown(original, VK_RETURN, 0u), "editable submit is consumed");
    Require(notifications == 1u && replacement.GetRoot() == combo, "submit callback transfers its owner without old-host continuation");
}
void TestComboBoxSelectionCallbackCanTransferItsOwner()
{
    using namespace DxUi;
    WindowHost original;
    WindowHost replacement;
    auto root   = std::make_unique<Panel>();
    auto* panel = root.get();
    auto* combo = panel->AddChild<ComboBox>();
    combo->SetItems({ComboBox::Item{L"one", L"One"}, ComboBox::Item{L"two", L"Two"}});
    original.SetRoot(std::move(root));
    size_t notifications = 0u;
    combo->SetOnSelectionChanged([&](size_t)
    {
        ++notifications;
        replacement.SetRoot(panel->TakeChild(0u));
    });
    Require(combo->OnChar(original, L't', 0u), "typeahead commits a matching item");
    Require(notifications == 1u && replacement.GetRoot() == combo && combo->GetSelectedIndex() == std::optional<size_t>{1u},
            "selection callback transfers the committed control without an old-host continuation");
}
void TestComboBoxPopupCallbackTransferDoesNotOpenOnOldHost()
{
    using namespace DxUi;
    WindowHost original;
    WindowHost replacement;
    auto root   = std::make_unique<Panel>();
    auto* panel = root.get();
    auto* combo = panel->AddChild<ComboBox>();
    combo->SetItems({ComboBox::Item{L"one", L"One"}});
    original.SetRoot(std::move(root));
    bool transferred = false;
    combo->SetOnPopupRequested([&]()
    {
        auto owner  = panel->TakeChild(0u);
        transferred = owner.get() == combo;
        replacement.SetRoot(std::move(owner));
        return false;
    });
    Require(combo->OnKeyDown(original, VK_RETURN, 0u), "old popup request is consumed during host transfer");
    Require(transferred && replacement.GetRoot() == combo && ! combo->IsPopupOpen(),
            "unhandled popup callback cannot open a transferred control through the old host");
}
void TestComboBoxPopupCallbackKeepsItsCaptureWhenItDestroysTheComboBox()
{
    using namespace DxUi;

    WindowHost host;
    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetItems({ComboBox::Item{L"one", L"One"}, ComboBox::Item{L"two", L"Two"}});
    host.SetRoot(std::move(root));

    std::wstring observed;
    combo->SetOnPopupRequested([payload = std::make_shared<std::wstring>(L"popup payload"), &host, &observed]()
    {
        host.SetRoot(std::make_unique<Panel>());
        observed = *payload;
        return false;
    });

    static_cast<void>(combo->OnKeyDown(host, VK_RETURN, 0u));

    Require(observed == L"popup payload", "popup callback capture remains alive after destroying the ComboBox");
    Require(dynamic_cast<const Panel*>(host.GetRoot()) != nullptr, "popup callback replacement root remains installed");
}

void TestComboBoxPopupCallbackKeepsItsCaptureWhenItReplacesItself()
{
    using namespace DxUi;

    WindowHost host;
    ComboBox combo;
    combo.SetItems({ComboBox::Item{L"one", L"One"}});

    std::wstring observed;
    combo.SetOnPopupRequested([payload = std::make_shared<std::wstring>(L"popup replacement payload"), &combo, &observed]()
    {
        combo.SetOnPopupRequested({});
        observed = *payload;
        return true;
    });

    const bool handled = combo.OnKeyDown(host, VK_RETURN, 0u);

    Require(handled, "ComboBox handles Enter after its popup callback claims the request");
    Require(observed == L"popup replacement payload", "popup callback capture remains alive after its setter replaces the callable");
    Require(! combo.IsPopupOpen(), "claimed popup callback leaves the popup closed");
}

void TestComboBoxTextChangedCallbackRetainsMutableStateAcrossNotifications()
{
    using namespace DxUi;

    ComboBox combo;
    combo.SetEditable(true);
    std::vector<int> observedCounts;
    combo.SetOnTextChanged([count = 0, &observedCounts](std::wstring_view) mutable { observedCounts.push_back(++count); });

    combo.SetTextAndNotify(L"first");
    combo.SetTextAndNotify(L"second");

    Require(observedCounts == std::vector<int>{1, 2}, "ComboBox text-change callback state advances across notifications");
}

void TestComboBoxSubmittedCallbackRetainsMutableStateAcrossSubmissions()
{
    using namespace DxUi;

    WindowHost host;
    ComboBox combo;
    combo.SetEditable(true);
    std::vector<int> observedCounts;
    combo.SetOnSubmitted([count = 0, &observedCounts]() mutable { observedCounts.push_back(++count); });

    static_cast<void>(combo.OnKeyDown(host, VK_RETURN, 0u));
    static_cast<void>(combo.OnKeyDown(host, VK_RETURN, 0u));

    Require(observedCounts == std::vector<int>{1, 2}, "ComboBox submitted callback state advances across Enter notifications");
}

void TestComboBoxSelectionCallbackRetainsMutableStateAcrossSelections()
{
    using namespace DxUi;

    WindowHost host;
    ComboBox combo;
    combo.SetItems({ComboBox::Item{L"alpha", L"Alpha"}, ComboBox::Item{L"beta", L"Beta"}, ComboBox::Item{L"cherry", L"Cherry"}});
    std::vector<int> observedCounts;
    combo.SetOnSelectionChanged([count = 0, &observedCounts](size_t) mutable { observedCounts.push_back(++count); });

    Require(combo.OnChar(host, L'b', 0u), "typeahead selects the beta item");
    Require(combo.OnChar(host, L'c', 0u), "typeahead selects the cherry item");

    Require(observedCounts == std::vector<int>{1, 2}, "ComboBox selection callback state advances across selections");
}

void TestComboBoxPopupCallbackRetainsMutableStateAcrossRequests()
{
    using namespace DxUi;

    WindowHost host;
    ComboBox combo;
    combo.SetItems({ComboBox::Item{L"one", L"One"}});
    std::vector<int> observedCounts;
    combo.SetOnPopupRequested([count = 0, &observedCounts]() mutable
    {
        observedCounts.push_back(++count);
        return true;
    });

    Require(combo.OnKeyDown(host, VK_RETURN, 0u), "first popup request is claimed by the callback");
    Require(combo.OnKeyDown(host, VK_RETURN, 0u), "second popup request is claimed by the callback");

    Require(observedCounts == std::vector<int>{1, 2}, "ComboBox popup callback state advances across requests");
    Require(! combo.IsPopupOpen(), "claimed popup requests leave the popup closed");
}

void TestComboBoxTextChangeSnapshotCleanupRetiresRootBeforeCallerContinues()
{
    using namespace DxUi;

    WindowHost host;
    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetEditable(true);
    host.SetRoot(std::move(root));

    bool cleanupRan = false;
    combo->SetOnTextChanged([payload = MakeRetainedCallbackCleanupThatClearsRoot(host, cleanupRan), combo](std::wstring_view)
    {
        combo->SetOnTextChanged({});
        static_cast<void>(payload);
    });

    const bool handled = combo->OnChar(host, L'x', 0u);

    Require(handled, "text-change cleanup leaves the typed character handled");
    Require(cleanupRan && host.GetRoot() == nullptr, "releasing the text callback snapshot retires the root");
}

void TestComboBoxEditableSurrogateDecoupledFromTypeahead()
{
    using namespace DxUi;

    WindowHost host;
    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetItems({
        ComboBox::Item{L"apple", L"Apple"},
        ComboBox::Item{L"banana", L"Banana"},
        ComboBox::Item{L"berry", L"Berry"},
    });
    combo->SetBounds(D2D1::RectF(10.0f, 10.0f, 220.0f, 44.0f));
    root->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 100.0f));
    host.SetRoot(std::move(root));
    host.SetFocusControl(combo);

    // Non-editable typeahead builds _typeaheadBuffer; switching to Edit must clear/isolate it from UTF-16 lead surrogates.
    Require(combo->OnChar(host, L'b', 0u) && combo->OnChar(host, L'e', 0u), "selection typeahead accepts prefix characters");
    Require(combo->GetSelectedIndex() == std::optional<size_t>{2u}, "typeahead matched Berry");

    combo->SetVariant(ComboBoxVariant::Edit);
    combo->SetText(L"");
    Require(combo->OnChar(host, static_cast<wchar_t>(0xD83D), 0u), "editable lead surrogate is buffered");
    Require(combo->OnChar(host, static_cast<wchar_t>(0xDE00), 0u), "editable trail surrogate pairs cleanly");
    const std::wstring expectedEmoji{static_cast<wchar_t>(0xD83D), static_cast<wchar_t>(0xDE00)};
    Require(combo->GetText() == expectedEmoji, "DXUI-SM-04 surrogate pair inserts cleanly without leaking typeahead prefix");

    // OnMouseDown clears pending lead surrogate so a stray trail surrogate afterwards is ignored.
    Require(combo->OnChar(host, static_cast<wchar_t>(0xD83D), 0u), "buffer second lead surrogate");
    static_cast<void>(combo->OnMouseDown(host, D2D1::Point2F(20.0f, 24.0f), false, 0u));
    Require(combo->OnChar(host, static_cast<wchar_t>(0xDE00), 0u) && combo->GetText() == expectedEmoji,
            "DXUI-SM-04 stray trail surrogate after mouse down does not reuse cleared lead surrogate");
}

// W10.1: the popup's rows on the list extents. What a paint, a hover hit test, Page Down and bringing a far item into view
// (End) read from the filtered list (popups.comboBoxPopupRowsRead), on a popup opened at its middle item.
struct PopupRowWork
{
    uint64_t open   = 0u;
    uint64_t paint  = 0u;
    uint64_t hit    = 0u;
    uint64_t page   = 0u;
    uint64_t reveal = 0u;
};

PopupRowWork MeasureComboBoxPopupRowWork(size_t itemCount)
{
    using namespace DxUi;

    WindowHost host;
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_SIZE, 0, MAKELPARAM(360, 400), handled));
    Require(handled, "host size update handled for the large popup test");

    ComboBox combo;
    combo.SetBounds(D2D1::RectF(10.0f, 10.0f, 150.0f, 38.0f));
    std::vector<ComboBox::Item> items(itemCount);
    for (size_t index = 0u; index < itemCount; ++index)
    {
        items[index] = ComboBox::Item{std::to_wstring(index), std::to_wstring(index)}; // short: no heap block per string
    }
    combo.SetItems(std::move(items));
    const size_t middle = itemCount / 2u;
    combo.SetSelectedIndex(middle);

    PopupRowWork work;
    const auto shown = [&](size_t index)
    {
        const D2D1_RECT_F rect = combo.DebugGetPopupItemRect(index, &host);
        return rect.bottom > rect.top && rect.right > rect.left;
    };
    {
        const Detail::WorkCounterScope scope;
        Require(combo.OnMouseDown(host, D2D1::Point2F(142.0f, 24.0f), false, 0), "the large popup opens");
        work.open = scope.Delta().popups.comboBoxPopupRowsRead;
    }
    Require(shown(middle) && ! shown(middle + 8u), "opening scrolls the selected middle item to the bottom row");
    {
        const Detail::WorkCounterScope scope;
        combo.PaintOverlay(host);
        work.paint = scope.Delta().popups.comboBoxPopupRowsRead;
    }
    const D2D1_RECT_F above = combo.DebugGetPopupItemRect(middle - 1u, &host);
    Require(above.bottom > above.top, "the row above the middle is shown");
    {
        const Detail::WorkCounterScope scope;
        static_cast<void>(combo.OnMouseMove(host, D2D1::Point2F((above.left + above.right) * 0.5f, (above.top + above.bottom) * 0.5f), 0));
        work.hit = scope.Delta().popups.comboBoxPopupRowsRead;
    }
    Require(combo.DebugGetHoveredPopupIndex() == std::optional<size_t>{middle - 1u}, "the hit test finds the row above the middle");
    {
        const Detail::WorkCounterScope scope;
        Require(combo.OnKeyDown(host, VK_NEXT, 0), "Page Down is handled in the large popup");
        work.page = scope.Delta().popups.comboBoxPopupRowsRead;
    }
    Require(combo.GetSelectedIndex().has_value() && combo.GetSelectedIndex().value() > middle - 1u && shown(combo.GetSelectedIndex().value()),
            "Page Down moves forward and keeps the row in view");
    {
        const Detail::WorkCounterScope scope;
        Require(combo.OnKeyDown(host, VK_END, 0), "End is handled in the large popup");
        work.reveal = scope.Delta().popups.comboBoxPopupRowsRead;
    }
    Require(combo.GetSelectedIndex() == std::optional<size_t>{itemCount - 1u} && shown(itemCount - 1u), "End brings the last item into view");
    return work;
}

void TestComboBoxLargePopupReadsOnlyTheRowsItShows()
{
    // Opening measures every item's width once (one DirectWrite layout each, popups.comboBoxItemWidthMeasurements), and
    // the items are a vector of strings: that, not the row arithmetic, bounds the count a Debug run affords.
    constexpr size_t kSmallItems = 1'000u;
    constexpr size_t kLargeItems = 250'000u;
    const auto started           = std::chrono::steady_clock::now();
    const PopupRowWork fewRows   = MeasureComboBoxPopupRowWork(kSmallItems);
    const auto between           = std::chrono::steady_clock::now();
    const PopupRowWork manyRows  = MeasureComboBoxPopupRowWork(kLargeItems);
    const auto finished          = std::chrono::steady_clock::now();
    const auto milliseconds = [](auto duration) { return static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(duration).count()); };
    std::printf("ComboBox popup rows read at %zu / %zu items: open %llu / %llu, paint %llu / %llu, hit %llu / %llu, page %llu / %llu, reveal %llu / %llu "
                "(%lld ms / %lld ms)\n",
                kSmallItems,
                kLargeItems,
                static_cast<unsigned long long>(fewRows.open),
                static_cast<unsigned long long>(manyRows.open),
                static_cast<unsigned long long>(fewRows.paint),
                static_cast<unsigned long long>(manyRows.paint),
                static_cast<unsigned long long>(fewRows.hit),
                static_cast<unsigned long long>(manyRows.hit),
                static_cast<unsigned long long>(fewRows.page),
                static_cast<unsigned long long>(manyRows.page),
                static_cast<unsigned long long>(fewRows.reveal),
                static_cast<unsigned long long>(manyRows.reveal),
                milliseconds(between - started),
                milliseconds(finished - between));

    // A binary search over n rows compares about log2(n) of them; an action makes a few. Everything else is the rows shown.
    uint64_t growth = 0u;
    for (size_t ratio = kLargeItems / kSmallItems; ratio > 1u; ratio /= 2u)
    {
        ++growth;
    }
    const uint64_t allowed = 4u * (growth + 1u);
    Require(fewRows.paint <= 64u && fewRows.hit <= 64u && fewRows.page <= 64u && fewRows.reveal <= 64u, "an action reads a handful of rows");
    Require(manyRows.paint <= fewRows.paint + allowed, "a paint reads the rows it shows, whatever the item count");
    Require(manyRows.hit <= fewRows.hit + allowed, "a hit test reads no row beyond the one it finds and a search");
    Require(manyRows.page <= fewRows.page + allowed, "Page Down reads no row beyond the target and a search");
    Require(manyRows.reveal <= fewRows.reveal + allowed, "bringing a far item into view reads no row beyond the target and a search");
}

} // namespace

void RunComboBoxTests()
{
    DXUI_RUN_TEST(TestComboBoxSubmissionCallbackCanTransferItsOwner);
    DXUI_RUN_TEST(TestComboBoxSelectionCallbackCanTransferItsOwner);
    DXUI_RUN_TEST(TestComboBoxPopupCallbackTransferDoesNotOpenOnOldHost);
    DXUI_RUN_TEST(TestComboBoxPopupCallbackKeepsItsCaptureWhenItDestroysTheComboBox);
    DXUI_RUN_TEST(TestComboBoxPopupCallbackKeepsItsCaptureWhenItReplacesItself);
    DXUI_RUN_TEST(TestComboBoxTextChangedCallbackRetainsMutableStateAcrossNotifications);
    DXUI_RUN_TEST(TestComboBoxSubmittedCallbackRetainsMutableStateAcrossSubmissions);
    DXUI_RUN_TEST(TestComboBoxSelectionCallbackRetainsMutableStateAcrossSelections);
    DXUI_RUN_TEST(TestComboBoxPopupCallbackRetainsMutableStateAcrossRequests);
    DXUI_RUN_TEST(TestComboBoxTextChangeSnapshotCleanupRetiresRootBeforeCallerContinues);
    DXUI_RUN_TEST(TestComboBoxInputLeavesAComboBoxTheFocusCallbackDestroyed);
    DXUI_RUN_TEST(TestEditableComboBoxTextCallbackKeepsItsSnapshotDuringReentry);
    DXUI_RUN_TEST(TestEditableComboBoxImportReportsWhenTextChangedDestroysComboBox);
    DXUI_RUN_TEST(TestComboBoxSelectionStopsAfterSelectionChangedDestroysComboBox);
    DXUI_RUN_TEST(TestComboRightClickInvokesContextMenuWithoutOpeningPopup);
    DXUI_RUN_TEST(TestComboBoxClosesOnFocusLoss);
    DXUI_RUN_TEST(TestComboBoxLeavesAltHeldSpaceAndEnterToTheSystem);
    DXUI_RUN_TEST(TestComboBoxLeavesAltF4ToTheSystem);
    DXUI_RUN_TEST(TestComboBoxSecondClickTogglesPopupClosed);
    DXUI_RUN_TEST(TestAttachedComboBoxSentMouseHoverAndOutsideDismiss);
    DXUI_RUN_TEST(TestComboBoxPopupOverlayBlocksUnderlyingHover);
    DXUI_RUN_TEST(TestComboBoxPopupOverlayBlocksUnderlyingClick);
    DXUI_RUN_TEST(TestComboBoxPopupInsideScrolledPanelUsesViewportCoordinates);
    DXUI_RUN_TEST(TestScrollPanelPaintsOverlaysInScrolledViewportCoordinates);
    DXUI_RUN_TEST(TestAttachedComboBoxPopupMouseLeaveRestoresKeyboardHighlightedItem);
    DXUI_RUN_TEST(TestComboBoxPopupFlipsAboveWhenBelowSpaceIsInsufficient);
    DXUI_RUN_TEST(TestAttachedComboBoxFlippedPopupItemRectsStayInsidePopupBounds);
    DXUI_RUN_TEST(TestComboBoxPageDownUsesClampedVisiblePopupRows);
    DXUI_RUN_TEST(TestComboBoxLargePopupReadsOnlyTheRowsItShows);
    DXUI_RUN_TEST(TestComboBoxPopupWidensForLongVisibleEntries);
    DXUI_RUN_TEST(TestComboBoxPopupWidthRemainsStableAcrossPopupScroll);
    DXUI_RUN_TEST(TestComboBoxPopupScrollbarPagesLongLists);
    DXUI_RUN_TEST(TestComboBoxPopupScrollbarThumbGutterDragThroughWindowHost);
    DXUI_RUN_TEST(TestComboBoxPopupCapsVisibleItemsAndScrolls);
    DXUI_RUN_TEST(TestComboBoxPopupWheelScrollsTheUsersLinesAndAccumulatesFractions);
    DXUI_RUN_TEST(TestComboBoxPopupTouchpadScrollsAnItemPerLineShare);
    DXUI_RUN_TEST(TestComboBoxTypeaheadSelectsMatchingItem);
    DXUI_RUN_TEST(TestComboBoxEightItemsAllFitInDefaultPopup);
    DXUI_RUN_TEST(TestComboBoxSetMaxVisibleItemsAllowsLargerPopup);
    DXUI_RUN_TEST(TestComboBoxTouchRowsKeepGeometryAndSelectionCoherent);
    DXUI_RUN_TEST(TestComboBoxLocalizedNoMatchesRefreshesOpenPopup);
    DXUI_RUN_TEST(TestComboBoxCompactEditableTextRectPreservesInsetAndWidth);
    DXUI_RUN_TEST(TestNativeEditableComboBoxEmojiUsesColorFontRendering);
    DXUI_RUN_TEST(TestComboBoxCompactPopupItemTextRectPreservesInsetAndWidth);
    DXUI_RUN_TEST(TestComboBoxPopupUsesRoundSmallCornerRadius);
    DXUI_RUN_TEST(TestComboBoxRainbowPopupUsesAccentDerivedHighlight);
    DXUI_RUN_TEST(TestComboBoxEditableSurrogateDecoupledFromTypeahead);
}
