#pragma once
#include <DxUi/Configuration.h>
#include <windows.h>

// DxUi's private window messages. Each one is registered by name with RegisterWindowMessageW, so its value lies in
// 0xC000-0xFFFF and belongs to that name for the whole session: no application message (WM_USER or WM_APP based) can
// share it, and an application reserves no value for DxUi. A window procedure forwards every message, registered ones
// included, to HandleMessage. A name reads RedSalamanders.DxUi.<Component>.<Purpose>.v<N>; a message whose parameters
// change takes the next version, so modules that link different DxUi revisions never read each other's parameters.
//
// An accessor registers its message the first time it is called and returns that cached result afterwards, so no
// message path registers anything. A failed registration stays failed and is 0, which is WM_NULL: a sender never posts
// or sends it, and Matches never recognizes it, so no receiver takes WM_NULL for one of DxUi's messages.
namespace DxUi::WndMsg
{
// A registered message, or 0 when its registration failed. It does not compare with a message: a receiver asks Matches,
// and a sender posts or sends `value` only once it has checked that the message is nonzero.
struct RegisteredMessage final
{
    UINT value = 0u;

    [[nodiscard]] constexpr explicit operator bool() const noexcept
    {
        return value != 0u;
    }

    [[nodiscard]] constexpr bool Matches(UINT message) const noexcept
    {
        return value != 0u && message == value;
    }
};

// RegisterWindowMessageW returns a value from 0xC000-0xFFFF, or 0 when it fails; nothing else counts as registered.
[[nodiscard]] inline RegisteredMessage Register(const wchar_t* name) noexcept
{
    const UINT message = RegisterWindowMessageW(name);
    return RegisteredMessage{message >= 0xC000u && message <= 0xFFFFu ? message : 0u};
}

// Messages to an application window that a ControlHost is attached to, which its procedure passes to HandleMessage.

// Posted when the window gains focus; its dispatch ends that message-loop turn. wParam names the turn.
[[nodiscard]] inline RegisteredMessage WindowHostFocusGainTurnEnd() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.WindowHost.FocusGainTurnEnd.v1");
    return message;
}

// Posted by a native host's frame pacer from a thread-pool wait on its swap chain's frame-latency object (W3.6). wParam is
// the wait's request identity, never reused; lParam is 0. It carries no payload.
[[nodiscard]] inline RegisteredMessage WindowHostPacedFrame() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.WindowHost.PacedFrame.v1");
    return message;
}

// Posted by a native host whose pending pointer move lost the pacer wait that would have dispatched it (its swap chain was
// released: a resize, a device loss) (W3.7). Its dispatch dispatches the pending move, if one is still pending. wParam and
// lParam are 0. It carries no payload.
[[nodiscard]] inline RegisteredMessage WindowHostPointerMoveFlush() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.WindowHost.PointerMoveFlush.v1");
    return message;
}

// Posted by a native host whose own window was hidden (W9.2): its dispatch releases the hidden window's video memory, if the
// host is still attached and the window still hidden. A window DestroyWindow hides is destroyed before it can receive it.
// wParam is the request's identity, never reused; lParam is 0. It carries no payload.
[[nodiscard]] inline RegisteredMessage WindowHostHiddenRelease() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.WindowHost.HiddenRelease.v1");
    return message;
}

// Sent by ShutdownAllWindowHostsForProcessExit to detach a host on its own thread.
[[nodiscard]] inline RegisteredMessage WindowHostProcessExitDetach() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.WindowHost.ProcessExitDetach.v1");
    return message;
}

// Posted to run a UI Automation provider's action on the window's thread; lParam is a posted-payload token.
[[nodiscard]] inline RegisteredMessage AccessibilityUiThreadAction() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.Accessibility.UiThreadAction.v1");
    return message;
}

// Sent from another thread to create the window's root UI Automation provider; lParam is a bounded payload token.
// Version 2 replaces version 1's writable pointer parameter with owned token transport.
[[nodiscard]] inline RegisteredMessage AccessibilityCreateProvider() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.Accessibility.CreateProvider.v2");
    return message;
}

// Coalesced owner-thread publication. wParam is an attachment cookie; no pointer or payload is borrowed.
[[nodiscard]] inline RegisteredMessage AccessibilityFlush() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.Accessibility.Flush.v1");
    return message;
}

// Posted by ContextMenu::PostMenuBarHover to a window of a modal menu's thread. That menu's loop takes it from any of
// the thread's windows and calls switchRootFromMenuBarHover with the hovered item (wParam) and sequence (lParam).
[[nodiscard]] inline RegisteredMessage ContextMenuRootHoverChanged() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.ContextMenu.RootHoverChanged.v1");
    return message;
}

// Messages DxUi posts or sends to its own menu popup windows.

// Invokes a row for a UI Automation client; lParam is a posted-payload token naming the popup and the row.
[[nodiscard]] inline RegisteredMessage MenuPopupAccessibleInvoke() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.MenuPopup.AccessibleInvoke.v1");
    return message;
}

// Repaints a popup once a row's accessibility element took the focus; lParam is a posted-payload token naming the popup
// and the row.
[[nodiscard]] inline RegisteredMessage MenuPopupAccessibleFocus() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.MenuPopup.AccessibleFocus.v1");
    return message;
}

// Finalizes an asynchronous session that a failed DPI reflow dismissed inside a window operation.
[[nodiscard]] inline RegisteredMessage MenuPopupDeferredFinalize() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.MenuPopup.DeferredFinalize.v1");
    return message;
}

// Lets the window under the pointer choose its cursor, outside any menu handler (see ApplyMenuPointerCursor).
[[nodiscard]] inline RegisteredMessage MenuPopupForwardCursor() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.MenuPopup.ForwardCursor.v1");
    return message;
}

// Diagnostics probes (DXUI_ENABLE_DIAGNOSTICS) that read or set a popup's state from another thread.

[[nodiscard]] inline RegisteredMessage MenuPopupDebugCaptureBitmap() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.MenuPopup.DebugCaptureBitmap.v1");
    return message;
}

[[nodiscard]] inline RegisteredMessage MenuPopupDebugGetItemText() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.MenuPopup.DebugGetItemText.v1");
    return message;
}

[[nodiscard]] inline RegisteredMessage MenuPopupDebugSetBackdrop() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.MenuPopup.DebugSetBackdrop.v1");
    return message;
}

[[nodiscard]] inline RegisteredMessage MenuPopupDebugGetState() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.MenuPopup.DebugGetState.v1");
    return message;
}

[[nodiscard]] inline RegisteredMessage MenuPopupDebugGetItemRect() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.MenuPopup.DebugGetItemRect.v1");
    return message;
}

[[nodiscard]] inline RegisteredMessage MenuPopupDebugGetItemPaint() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.MenuPopup.DebugGetItemPaint.v1");
    return message;
}

[[nodiscard]] inline RegisteredMessage MenuPopupDebugGetItemLayout() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.MenuPopup.DebugGetItemLayout.v1");
    return message;
}

#if DXUI_ENABLE_DIAGNOSTICS
// Tests only: posted to a window of a menu's thread by DebugPostMenuLoopMessageForTest. The menu's modal loop, when it
// retrieves it, handles the message the test queued instead (Windows refuses to post a WM_POINTER* message).
[[nodiscard]] inline RegisteredMessage MenuLoopDebugReplay() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.MenuLoop.DebugReplay.v1");
    return message;
}
#endif

// Posted by TextInputServices to the application window it is attached to, to grant its coalesced deferred TSF lock;
// wParam is the service's dispatch cookie.
[[nodiscard]] inline RegisteredMessage TextInputServicesDeferredLock() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.TextInputServices.DeferredLock.v1");
    return message;
}

// Posted by an attached native text store to report external edits after a TSF lock unwinds; wParam is a host session cookie.
[[nodiscard]] inline RegisteredMessage NativeTextStoreDeferredWork() noexcept
{
    static const RegisteredMessage message = Register(L"RedSalamanders.DxUi.NativeTextStore.DeferredWork.v1");
    return message;
}
} // namespace DxUi::WndMsg
