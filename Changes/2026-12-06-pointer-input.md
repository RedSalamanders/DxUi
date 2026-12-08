- Native window hosts handle `WM_POINTER*` for touch and pen in their client area (plan W5.8): Windows no longer
  promotes those contacts to mouse messages, each contact keeps its own capture, pen pressure, tilt, barrel and eraser
  reach controls through the new `ControlHost::GetPointerDetails`, canceled contacts and a touch under a hovering pen
  (palm rejection) end without a click, and a touch held still for 800 ms clicks the secondary button when it lifts in
  place of Windows' press-and-hold, except on a control whose press is a held gesture (a Slider, a splitter, a
  scrollbar thumb), where the lift is an ordinary release. Each contact's role and button are decided at its press; a
  second contact's capture stays its own through nested message loops and the host's own capture release, and every
  capture ends, each control told once, at cancel mode, deactivation and another window's capture; a removed control
  is told and never reached again. One control serves one pointer at a time (a refused pointer stays refused until it
  ends), the mouse never drives, presses or ends a primary contact's gesture in either host, a press whose contact
  lifted in its handler's nested loop takes no capture and no slot in either host, and while a DxUi menu is open a
  touch or pen contact on any window of the thread goes to the menu as the mouse would (a press outside it dismisses
  it) and never reaches the controls behind it, while a contact's lift and leave on a window no DxUi host serves still
  reach that window. The contact whose press opened a menu, in either host whatever window owns the menu, is held as a
  mouse button would be: the menu stays open at its lift, which invokes and dismisses nothing even while another finger
  holds a row, and that lift is not delivered to the application. While a control is still handling a mouse press (the
  button is held), a touch or pen that presses is secondary, so the mouse's release still reaches its control (a press
  on empty space holds nothing, and a window host forgets a held press at deactivation, at its own loss of capture and
  when the mouse leaves without a capture); a mouse press whose handler opened a menu or a dialog no longer leaves later
  touch and pen presses secondary once the menu or dialog has closed; a mouse `Cancel` or a reset
  frees a consumed mouse press; and an embedded application must end every contact, and every handled mouse `Down`,
  with its `Up` or `Cancel` (a `Down` or `Cancel` for that id, `Detach` or a reset recovers a host whose contact never
  ended). The mouse wheel, touchpad, menu popups and non-client pointer messages
  are unchanged. API
  revision 6 source break: `PointerEvent::device` becomes `PointerEvent::pointer` (`PointerDetails`,
  `DXUI_HAS_POINTER_DETAILS`), so embedded dispatch carries pointer identity and kind and routes up to 10 contacts by
  id. Proven through a private pointer seam with synthetic messages (no injected input); real digitizer pressure, palm
  cancellation, long-press timing and touch on an open menu on hardware remain manual checks.
