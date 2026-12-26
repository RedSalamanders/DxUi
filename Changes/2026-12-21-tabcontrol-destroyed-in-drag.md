- Fix a use after free in a `TabControl` on an embedded host whose application destroys the control inside
  `requestPreparation` while a tab is dragged to a new place.
  - The two ways in: a change that ends the drag (the control disabled, hidden or resized, a tab retitled, removed or
    hidden, the children cleared, reordering turned off, the capture lost), and a tick that scrolls the tab strip while the
    dragged tab is held at its end.
  - What the control shows is unchanged: each of those changes repaints the whole control as before.
