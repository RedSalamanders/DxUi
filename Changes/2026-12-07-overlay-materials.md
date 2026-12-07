- Overlay materials no longer read the screen (plan item W5.12). A context menu or MenuBar popup window now takes DWM's
  transient backdrop (`DWMSBT_TRANSIENTWINDOW`) for every overlay material, with small rounded corners, and its window is
  the menu surface's tight bounds: DWM draws its border and shadow, and no rectangle of backdrop shows around it. The
  `ComboBox` list and a `PaintTransientSurface` whose backdrop holds no capture blur the view's own surface while they
  paint, so content that changes behind an open list shows through it in the same frame instead of the picture taken when
  it opened. Disjoint lists share one downsampled copy per frame; region frames under a blurred list equal whole frames.
  High Contrast draws the solid themed fill. The library makes no GDI capture of its own any more;
  `CaptureTransientSurfaceBackdrop` still captures for an application that calls it. New design tokens `material-*` give
  each material's blur and backdrop opacity.
