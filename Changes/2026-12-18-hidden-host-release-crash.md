- Fix a process fast fail when a shown native host window with an `HwndSwapChain` is destroyed: a hidden window now
  gives its video memory back at the next message it receives (the host posts one), not inside the hide, so the hide
  that `DestroyWindow` sends no longer shrinks the buffers to 1x1, which DXGI refuses with a fast fail on Windows 11
  while the window is being destroyed. A destroyed window releases its chain when it closes; a plain hide still shrinks
  before it releases, one message later. No hook is installed on the application's thread.
