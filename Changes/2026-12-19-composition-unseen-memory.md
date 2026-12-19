- A `WindowHost` in `CompositionSwapChain` mode may keep its swap chain's video memory while its window is minimized or
  hidden, until the window's next show, and the exception is now stated; the trim at a minimize or hide no longer calls
  `ID2D1Device::ClearResources`, so repeated hides or minimizes no longer add up on the device.
  - DxUi still clears the visual's content, commits, releases the chain, flushes and trims at the minimize or hide, but
    DirectComposition may still hold the chain then. Measured once: a 1080p window kept 10,485,760 B in a Release build
    on an AMD Radeon; a Debug build, and another Radeon, returned them at once. DxUi does not wait for the commit (that
    blocked the UI thread about 47 ms) and does not wake while the window is unseen.
  - What the mode promises for each hide or minimize: no swap chain held while unseen, no more video memory while
    unseen than just before, and after the show the level from before the first hide or minimize plus a one-time step.
  - On the AMD Radeon measured, each `ClearResources` of the trim followed by a frame left 2,097,152 B on the device
    (held below the Direct3D 11 runtime, no live object count grew) until the device was released, in both modes, when
    the window drew a `Checkbox` or a `Toggle`. Without the call, 40 hides or minimizes of the FX13 window leave
    503,808 B once. What the trim gives up: Direct2D's caches stay while unseen, 2,883,584 B on a 1080p scene that fills
    them (nothing measurable on FX13), never more than the 32 MiB texture cap. A clear that spares what was used lately
    grew the same way once the window had drawn nothing for longer than that time. `GraphicsDevice::ClearCachedResources`
    is unchanged.
  - The `WindowHost` tests of a minimized and a hidden window now require these promises over 6 spells, with every show
    within 1 MiB of the level before the first, and count no Direct2D clear in the trim.
