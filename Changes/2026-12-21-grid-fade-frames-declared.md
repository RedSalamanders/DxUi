- The frames of a `Grid`'s row hover fade and selection fade no longer count as undeclared repaints for UI Automation.
  - Each frame repainted the fading rows without telling the accessibility layer that nothing UI Automation reads had
    changed, so with a client listening the next publication could be a whole one. They are now declared, as the rows'
    glide already was, for the library's own `Grid`; a class derived from `Grid` keeps reporting its own changes.
  - Covered by the new tests `TestAccessibilityGridHoverFadeFramesAreDeclaredRepaints` and
    `TestAccessibilityGridSelectionFadeFramesAreDeclaredRepaints`.
