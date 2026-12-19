- Tests: the control motion catalog on a window host runs in four parts per theme, far inside the 300 s deadline.
  - The three tests of 163 to 275 s became twelve (`TestControlMotionCatalogOnWindowHostLight1of4` and siblings):
    a row runs in the part of its index in the catalog modulo four, so a new row needs no edit.
  - `TestControlMotionCatalogOnWindowHostPartsCoverEveryRowOnce` (no window) requires every row of a theme in
    exactly one part.
  - Every check of every row still runs on a real window host; the parts took 33 to 80 s in x64 Debug, Release
    and ASan Debug.
