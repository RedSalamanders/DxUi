- A `WindowHost` in `CompositionSwapChain` mode may keep its swap chain's video memory while its window is minimized or
  hidden, until the window's next show; the library is unchanged, and the exception is now stated.
  - DxUi still clears the visual's content, commits, releases the chain, flushes and trims at the minimize or hide, but
    DirectComposition may still hold the chain then. Measured once: a 1080p window kept 10,485,760 B in a Release build
    on an AMD Radeon; a Debug build, and another Radeon, returned them at once. DxUi does not wait for the commit (that
    blocked the UI thread about 47 ms) and does not wake while the window is unseen.
  - What the mode promises for each hide or minimize: no swap chain held while unseen, no more video memory while
    unseen than just before, and after the show the level from before plus what the trim leaves on the device.
  - The video memory contract now states that, in both modes, each trim's `ID2D1Device::ClearResources` followed by a
    frame leaves 2 MiB on the device on the AMD Radeon measured, held below the Direct3D 11 runtime (no live object
    count grows) until the device is released, so repeated hides or minimizes add up on that hardware.
  - The `WindowHost` tests of a minimized and a hidden window now require these promises in that mode, bound the trim's
    residue per spell at 3 MiB, and report whether the chain came back while unseen and the growth over the spells.
