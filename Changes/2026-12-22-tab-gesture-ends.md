- Letting go of the mouse on a `TabControl` closes, selects or drops only the tab that was pressed.
  - When the application removed, hid or added tabs while the button was held on a tab or on its close button, the
    release could close or select the tab that had slid under the pointer. A press on a close button, and a press on a
    tab with reordering off, now act on the pressed tab, or do nothing when that tab is gone. With reordering on, the
    default, a press on a tab is a drag that has not started: a tab added, removed, hidden, shown, retitled or made
    closable or not ends it, and the release does nothing. A new tooltip or a selection set by the application does
    not. A tab removed, or reordering turned off, while a drop is being made ends the drag: no other tab is moved and
    `SetOnTabReordered` is not called.
  - A right click during a tab drag, or during a press held on a tab or on a close button, leaves it alone: the left
    button's release acts. It used to cancel the press or the drag. An embedded host then kept showing the strip in
    the drag's preview until something else repainted it; a window repainted it as its capture went.
  - A press starts no drag and no close when the application hides or removes the pressed tab, or disables or hides
    the control, in the selection callback or as another window is told that the press took its capture. A press on a
    close button also ends when its focus callback does so: in an embedded host a later release could close the tab. A
    release closes, selects and drops nothing when the application disables or hides the control, or a control that
    contains it, as the window is told that the capture went or as the drop asks an embedded host for a frame.
  - The application may move the control to another host in a close-request or closed callback, in a focus callback or
    as a drag loses its capture. The control asks nothing more of the host it left. The application must still keep
    that host alive until the input it is dispatching has returned: the host reads itself after the callback.
  - The application may destroy the control, or change its tabs, when its window is told that the capture went
    (`WM_CAPTURECHANGED`) as a change of the tabs, bounds, density, flow direction or state ends a drag. The control
    read freed memory there.
