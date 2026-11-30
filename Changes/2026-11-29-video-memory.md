- A native window host gives its video memory back when its own window is minimized or hidden (performance and motion plan
  item W9.2, [hosting](../docs/hosting.md#video-memory)). Before, a minimized window's swap chain was released by the
  zero-size rule but its destruction was never submitted, so a 1080p window held 18,309,120 B of local video memory while
  minimized or hidden (RTX 5080). Now the host clears its composition visual's content and releases its chain; once no
  native window or popup on the thread presents, it trims DxUi's own device (`ClearResources`, `ClearState` and `Flush`,
  `IDXGIDevice3::Trim`). The minimized window then reads 9,150,464 B: the whole chain is returned, and what stays is the
  device's own floor after its first present (8,921,088 B on that adapter, the same at every window size), so the plan's
  8 MiB minimized line is not met. A real hide holds the frame schedule at once, as a minimize does, and the restore or
  show paints one whole frame. A new composition chain becomes its visual's content only after its first frame is
  presented. Direct2D's caches on a thread's native device are capped at 32 MiB. Additive API:
  `GraphicsDevice::ClearCachedResources()` (a hint an embedded application calls before it trims its own device; DxUi
  never trims, clears or flushes an application's device), `DxUi::QueryNativeVideoMemory` and `DxUi::NativeVideoMemory`;
  `ControlHost` gains one data member. New work counters `memory.swapChainsReleasedUnseen`, `memory.deviceTrims`,
  `memory.direct2dClears` and `memory.immediateContextFlushes`; new WindowHost tests `TestVideoMemory*`; receipt
  `Measurements/PerformanceAndMotion_2026-11-13/W9.2/README.md`. Not built: an idle trim of a shown window, a
  budget-change notification and destroying the device at a minimize. A child host minimized only through its top-level
  window and a redraw-blocked window keep their chains.
  Corrections after review, each shown by a test that fails before the change. A window hidden while another window
  of its thread stayed shown and idle kept its whole swap chain (about 9 MB at 1080p, 0 B returned) until that window
  happened to present: Direct3D destroys a released object only at a flush, the trim that flushes is skipped while
  another window presents, and the flush inside the release runs before the chain is released. The release now
  flushes DxUi's own immediate context after it on every path, with no `ClearState` and no `Trim` where the trim is
  skipped (`TestVideoMemoryUnseenBesideShownWindowsReturnsItsChainOnHardware`: both modes, a minimize and a hide, beside
  one and two shown windows). A hide of a minimized window, a show that leaves it minimized and a minimize, hide,
  show-minimized, restore sequence trimmed and cleared again for nothing; a host that has released now does nothing more
  until it has a swap chain again, and a host without chain and target no longer flushes at a zero-size report
  (`TestVideoMemoryUnseenTransitionsReleaseAndTrimOnce` gives the exact counters of every transition). A composition
  content commit that fails now arms the recovery retry (one frame, doubling to one second), which commits again and
  asks for a frame, instead of waiting for the next present of a window that may stay idle
  (`TestVideoMemoryCompositionCommitFailureRetries`, with the failure injected). A hidden window used to keep its chain,
  so a show after a hide cost nothing; each show now creates a chain and presents a whole frame, measured in the receipt
  (`TestVideoMemoryShowAfterHideCost`) and stated in the contract and in the hosting guide. The test seams of the
  item stand under `DXUI_ENABLE_DIAGNOSTICS` like the library's other seams (that macro is fixed to 1, so they remain
  in every build), and the bare `int` of the diagnosis seam is an enum. `ControlHost` gains a second data member.
  The receipt now bounds the stale first image after a restore of a composition window (its cause is inferred, and
  stated so) and records the non-local video memory while minimized. Two tests keep guarding the item against later
  changes to the window host: `TestVideoMemoryMessageOrdersPresentWholeFrames` (sixteen orders of minimize, hide, show
  and restore messages, both modes, WARP and hardware, each presenting the whole frame of the current state) and
  `TestVideoMemoryIdleWhileUnseen` (an animating window is idle while minimized or hidden and animates again when seen).
