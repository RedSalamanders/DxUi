- Every `Grid` now shows the line along the bottom of its header under every column header: it was covered by the
  column headers' fills and showed only beyond the last column.
  - The line has the same colour, thickness and place as before (1, 1, 2 and 2 device pixels at 100, 125, 150 and 175%)
    and is drawn after the column headers, so a hovered, pressed, dragged or resized column header keeps it. The header's
    height, the first row's top, the hit areas and the UI Automation rectangles do not change.
  - Covered by the `Grid` suite, from pixels, in the light, dark and high-contrast themes, at 96, 120, 144 and 168 DPI and
    right to left. The gallery tiles `Grid / Cell variants` and `Grid / Rows still loading` change on that one line.
