- Native window hosts handle `WM_POINTER*` for touch and pen in their client area (plan W5.8): Windows no longer
  promotes those contacts to mouse messages, each contact keeps its own capture, pen pressure, tilt, barrel and eraser
  reach controls through the new `ControlHost::GetPointerDetails`, canceled contacts and a touch under a hovering pen
  (palm rejection) end without a click, and a touch held still for 800 ms clicks the secondary button when it lifts in
  place of Windows' press-and-hold, except on a control whose press is a held gesture (a Slider, a splitter, a
  scrollbar thumb), where the lift is an ordinary release. Each contact's role and button are decided at its press; a
  second contact's capture stays its own through nested message loops and the host's own capture release, and every
  capture ends, each control told once, at cancel mode, deactivation and another window's capture; a removed control
  is told and never reached again. One control serves one pointer at a time, a press whose contact lifted in its
  handler's nested loop takes no capture, and a touch or pen press on the owner window of an open DxUi menu dismisses
  it as a mouse press does. The mouse, touchpad, menu popups and non-client pointer messages are unchanged. API
  revision 6 source break: `PointerEvent::device` becomes `PointerEvent::pointer` (`PointerDetails`,
  `DXUI_HAS_POINTER_DETAILS`), so embedded dispatch carries pointer identity and kind and routes up to 10 contacts by
  id. Proven through a private pointer seam with synthetic messages (no injected input); real digitizer pressure, palm
  cancellation, long-press timing and touch on an open menu on hardware remain manual checks.
