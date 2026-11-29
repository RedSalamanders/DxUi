- A `WindowHost` now paints and presents only its paint region (performance and motion plan item W4.9,
  [Win32 host contract](../Specs/Rendering/Rendering_Win32Host.md#partial-present)): an attributed invalidation gives the window's
  update region the region's rectangles, `WM_PAINT` folds the update region (what Windows itself damaged included) into the paint
  region, and the frame clears and repaints each rectangle under an aliased clip and passes exactly those rectangles, clamped to the
  back buffer, to `Present1`. The scroll rectangle is not used. The next frame is whole after a new or resized swap chain, a device
  loss, a DPI change, changed text rendering, a show or restore, any present that did not return `S_OK`, any render that drew without
  presenting (except a completed capture, which paints whole itself), and an unattributed or over-half invalidation; a failed `Present1` that is not a device loss keeps its credit
  and repaints whole at once. New work counters: `frame.presentsPartial`, `frame.presentDirtyRects`, `frame.presentPixels` and one
  `frame.wholeFrames...` counter per reason. A drawing whose pixels depend on the paint clip (the shadow passes of `DrawDropShadow` and
  of a popup surface over content, such as a `Solid` `ComboBox` list, and a per-paint backdrop blur) declares it as it draws, and a
  region rectangle that meets it grows to it on both hosts, which closes W4.10's open point on the `Solid` `ComboBox` shadow. The
  frame verifier of the Debug and ASan Debug test programs checks every native region frame before it presents (inside the
  rectangles the whole frame, outside them nothing touched) and keeps the whole frame for a test that reads the presented image.
  `TestFramePacingFailedPresentKeepsTheCredit` provokes its real `DXGI_ERROR_INVALID_CALL` through a new test seam
  (`SetNextPresentRectOutOfBufferForTest`), since the host clamps its rectangles. `ControlHost`'s object layout changes again.
  Validated by the WindowHost suite's `TestPartialPresent*` tests (the buffer history and the native `FX1` gate on WARP and the
  hardware adapter in both presentation modes, the clip at 120, 144 and 168 DPI, the `Solid` shadow) and the embedded
  `TestSolidShadowRegionFramesEqualWholeFrames`; a menu popup's presented image is read after its keyboard highlight moves
  (`TestPartialPresentMenuPopupRowHighlightReachesThePresentedImage`). Open: the scroll rectangle (`FX9` at 120 Hz), which waits for W0.10's judged
  measurement on a quiet machine; the focus-taking `Menu` suites were not run.
