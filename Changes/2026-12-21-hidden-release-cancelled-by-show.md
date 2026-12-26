- A native window hidden and shown again before its thread's next message now keeps its swap chain if a redraw block
  (`WM_SETREDRAW` FALSE) on it, or a redraw block or a hide of its parent, follows the show. The release that the hide
  posts was dropped only if the window read as visible at that message, so the chain of a window shown again was
  released, and the window had to create one and paint whole afterwards. The show now cancels the release.
  - A frame that `RenderInitialFrameForShow` presents while the window is still hidden cancels it too: messages pumped
    between that call and the show no longer discard the frame, and the show renders nothing.
  - A window that stays hidden still gives its video memory back at its next message, also when a redraw block is made
    on it while it is hidden; a minimize, a detach and a destroy behave as before.
