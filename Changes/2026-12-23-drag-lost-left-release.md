- A tab drag or a `Grid` drag no longer goes on with no button held when the release of the left button never reached
  its window.
  - The drag ends with nothing moved or dropped when the right button is released while the left one is up, and at the
    next pointer move with no button held once the application has called `ControlHost::ReleaseMouseCapture`.
  - Code that calls `Grid::OnMouseMove` itself to continue a drag, with no capture held, now passes `MK_LBUTTON` in the
    modifiers, as the window host does; without it the move ends the drag.
