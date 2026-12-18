- Fix a process fast fail when a shown native host window with an `HwndSwapChain` is destroyed: the hide that
  `DestroyWindow` sends now releases the swap chain without the 1x1 buffer shrink, which DXGI refuses with a fast fail on
  Windows 11 while the window is being destroyed. A plain hide still shrinks before it releases.
