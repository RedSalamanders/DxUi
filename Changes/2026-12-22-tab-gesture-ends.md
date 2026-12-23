- Letting go of the mouse on a `TabControl` closes, selects or drops only the tab that was pressed.
  - When the application removed, hid or added tabs while the button was held on a tab or on its close button, the
    release could close or select the tab that had slid under the pointer. It now acts on the pressed tab, or does
    nothing when that tab is gone. A tab removed, or reordering turned off, while a drop is being made ends the drag:
    no other tab is moved and `SetOnTabReordered` is not called.
  - A right click during a tab drag leaves the drag alone. It used to end the drag and leave the strip in its preview
    until the next repaint.
  - The application may destroy the control, or change its tabs, when its window is told that the capture went
    (`WM_CAPTURECHANGED`) as a change of the tabs, bounds, density, flow direction or state ends a drag. The control
    read freed memory there.
