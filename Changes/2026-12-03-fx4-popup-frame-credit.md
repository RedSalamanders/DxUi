- The interactive menu fixture `FX4` is valid under native frame pacing (W0.4, W3.6). A menu popup's `WM_PAINT` renders
  only while its host holds a frame-latency credit; in Release a keyboard step is shorter than a display frame, so steps
  deferred their paint to a paced frame that a later step rendered, and the determinism gate failed with "a keyboard step
  did not render the popup". The runner now takes the open popup's credit before each keyboard step, outside the step's
  counters, through the new diagnostics seam `DebugWaitForContextMenuPopupFrameCreditForTest`; an open renders on the new
  popup's first credit. Every step renders its popup within its own pump, and a run in which any step deferred a popup
  paint fails as unmeasured. A Menu test covers the seam; the `FX4` receipt is retaken.
