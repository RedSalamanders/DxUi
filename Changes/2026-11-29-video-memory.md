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
