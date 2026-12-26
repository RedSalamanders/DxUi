- A native window hidden or minimized in the middle of a page change, or whose presentation is turned off, no longer holds
  the pictures of that motion until it is shown: less video memory is held while the window is unseen.
  - At the window's unseen release, a `PageHost` transition, a `TabControl` page change, a panel's layout glide and a
    `Tree` collapse land through the landing each control makes when it is hidden itself, which releases their pictures
    (up to 16 MiB per transition) before the device is trimmed. Shown again, the window shows those motions at rest.
  - Nothing else of the tree changes, no frame or wake is asked while the window is unseen, and a window with no such
    motion pays one walk of its tree. Application code that the landing runs (a `PageHost` detaching the page that left)
    may change the tree or the host; the release then lands nothing that was destroyed or moved.
