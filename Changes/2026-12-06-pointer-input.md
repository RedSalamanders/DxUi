- Native window hosts handle `WM_POINTER*` for touch and pen in their client area (plan W5.8): Windows no longer
  promotes those contacts to mouse messages, each contact keeps its own capture, pen pressure, tilt, barrel and eraser
  reach controls through the new `ControlHost::GetPointerDetails`, canceled contacts and a touch under a hovering pen
  (palm rejection) end without a click, and a touch held still for 800 ms clicks the secondary button when it lifts in
  place of Windows' press-and-hold. Each contact's role and button are decided at its press, and a second contact's
  capture stays its own through nested message loops, cancel mode, deactivation and control removal. The mouse, touchpad, menu popups and non-client pointer messages are unchanged. API revision 6
  source break: `PointerEvent::device` becomes `PointerEvent::pointer` (`PointerDetails`, `DXUI_HAS_POINTER_DETAILS`),
  so embedded dispatch carries pointer identity and kind and routes contacts by id. Proven through a private pointer
  seam with synthetic messages (no injected input); real digitizer pressure, palm cancellation and long-press timing on
  hardware remain manual checks.
