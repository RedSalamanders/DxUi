- A motion that starts from rest in an `EmbeddedHost` no longer repaints the whole view on its first frame: the wake
  that tells the application a frame is needed marks no region of its own, so that frame repaints only what moves.
  - What you see: nothing changes on the screen. A hover or focus fade, a tab's selection slide or any other motion
    begun while the view asked for nothing paints the moving control on its first frame, as on the frames after it;
    before, that one frame painted every pixel of the view (48,000 of 48,000 in a 400 by 120 test view).
  - A wake whose ticks change nothing (a control that asks for one tick and draws the same) still runs the tick and its
    `Prepare` paints no pixel. A `WindowHost` already behaved this way and is unchanged.
