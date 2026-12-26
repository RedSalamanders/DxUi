- A tab gesture or a `Grid` gesture whose left release never reached the control no longer goes on with no button
  held once its capture is gone too.
  - It ends when the right button is released while the left one is up, and at the next pointer move with no button
    held once the application has called `ControlHost::ReleaseMouseCapture`. No tab and no column is reordered; a
    column's width or a scroll position stays where the last move put it. While the host still holds the capture, a
    move goes on with the gesture as before.
  - Code that drives a control itself: a call of `Grid::OnMouseMove` or `TabControl::OnMouseMove` during a gesture
    with no capture held, and any call of `OnMouseUp` for the right button during one, now pass `MK_LBUTTON` in the
    modifiers while the left button is held, as the window host does. Without it the call ends the gesture, a header
    press included.
  - A `Grid` that an embedded application destroys inside the request made as its gesture ends this way (the end of a
    scroll thumb drag, or of a pan past the end) is no longer read afterwards.
