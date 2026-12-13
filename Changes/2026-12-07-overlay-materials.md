- Overlay materials no longer read the screen (plan item W5.12). A context menu or MenuBar popup window now takes DWM's
  transient backdrop (`DWMSBT_TRANSIENTWINDOW`) for every overlay material, with small rounded corners, and its window is
  the menu surface's tight bounds: DWM draws its border and shadow, and no rectangle of backdrop shows around it. DWM's
  backdrop and border follow the theme's light or dark mode, and a menu for which DWM refuses any part of this (the
  backdrop, the corners, the frame or the light or dark mode) draws the Solid material instead of a nearly transparent
  one. The
  `ComboBox` list and a `PaintTransientSurface` whose backdrop holds no capture blur the view's own surface while they
  paint, so content that changes behind an open list shows through it in the same frame instead of the picture taken when
  it opened. Each list copies and blurs only what lies under it and its blur's reach, so the work of a frame is bounded by
  the lists' own areas, and a list's picture never depends on another list; region frames under a blurred list equal whole
  frames.
  High Contrast draws the solid themed fill, and so does an overlay whose blur cannot be made in a paint. The memory the
  blur keeps stays below about 37 MiB per view, whatever the size and shape of the lists, is kept while a list stays on
  screen (also through frames that repaint other parts of the view), and is given back at the end of the frame that closes
  the last list and when the window is minimised or hidden. DxUi makes no GDI
  capture any more. Two visible changes for applications: `CaptureTransientSurfaceBackdrop` is kept so existing code
  compiles, but it captures nothing (it returns a backdrop without a capture), so a transient surface no longer shows
  anything from outside the view, such as the desktop behind the window; and a `TransientSurfaceBackdrop` without a
  capture, which used to draw no backdrop at all, now blurs the view behind the surface. An application that fills the
  capture fields itself keeps its picture. New design tokens `material-*` give each material's blur and backdrop opacity.
  - Moving the pointer from one control to another inside the same `ScrollPanel` now repaints both at once; before, the
    old control kept its hover colour until something else asked for a frame.
  - A right-to-left `TextField` no longer moves its text a little further at every repaint, so the text no longer
    shifts when the field turns left-to-right again or is moved into another panel.
  - A hidden page of a `PageHost` is no longer drawn: before, its controls showed where the page had last been laid out.
  - A right-to-left editable `ComboBox` with text wider than the box no longer moves its text at every repaint.
  - A control whose edge lies exactly on the edge of a scaled `ScrollPanel`'s viewport is now repainted, and its
    animations keep running: before, a faint line it draws along that edge could stay out of date.
  - The shadow of a menu, a `ComboBox` list or a flyout drawn with an offset (inside a shifted panel, for example) now
    lies under its surface: before, it was shifted by that offset a second time and showed beside the surface.
