- A menu popup's row highlight fades from row to row under `spring.micro` through the motion core (W5.4).
  - The row the pointer or the keys reach fades in and the row they leave fades out, in four slots of a block held only
    while a row moves; the fill, the text, the accelerator, the glyphs and the submenu arrow move together.
  - The highlighted item, submenus, commands and UI Automation change at once as before; only the picture fades, and
    each frame of the fade repaints the moving rows alone (at most two rows of a ten-row popup) and allocates nothing;
    the popup's paint skips the rows outside a frame's region and no longer allocates per row.
  - It lands at once under reduced motion, in High Contrast, in rainbow mode, on a scroll, when the rows are rebuilt and
    when the content is disabled.
  - The catalog gains two menu popup row highlight rows, run in Light, Dark and High Contrast.
