- A `WindowHost` now paints and presents only its paint region (performance and motion plan item W4.9,
  [Win32 host contract](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/Specs/Rendering/Rendering_Win32Host.md#partial-present)): an attributed invalidation gives the window's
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
  (`TestPartialPresentMenuPopupRowHighlightReachesThePresentedImage`). The scroll rectangle (`FX9` at 120 Hz) is not built
  here and was moved to a later step by the developer on 30 November 2026. Open: the focus-taking `Menu` suites were not run.
  - The frame verifier also checks outside a region frame's rectangles: from the swap chain's buffer history it predicts the
    image the frame will present and requires it to equal the whole frame, so a visible change that no invalidation reported
    (the duty to invalidate, now stated in the contract) fails the test that made it in the first region frame presented
    after it. To know the presented image it reads the back buffer of every whole frame while it is on; over the seven
    receipt suites the Debug test time was 798 s with the verifier and 796 s without, no suite doubling (Control grows most,
    72.5 s against 41.7 s). Negative controls: 576 stale pixels of a cell changed silently, and 36 pixels a control paints
    inside a region rectangle past the extent it declares. A census of the whole Debug list found no missed invalidation
    made by the existing tests; the ones new tests found are fixed in their own change.
  - Past sixteen recorded clip-dependent drawings (four before) a drawing is merged into the extent whose union with it is the
    smallest (`frame.clipDependentMerges`). The image stays right, but frames turn whole: of 40 seeded steps over an 800 x 480
    view, 8 frames were whole with 17 scattered shadows and 4 with 24 (each a drawing a rectangle cut), 36 with 48 (34 of them a
    union of distant drawings taking the region past half the view) and all 40 with 100 or 200 (all of them past half the view)
    (`TestPartialPresentScatteredClipDependentDrawingsMatchWholeFrames...`, which checks the image and prints these figures
    without a rule). A whole-frame requirement
    raised while a frame paints (a nested message pump delivering a show or a DPI change) is kept for the next frame instead of
    being cleared by the frame already running. Contract sentences corrected: a success status other than `S_OK`, which a
    flip-model chain is not expected to return; a whole frame counted once, under its first reason (a `SetWindowPos` hide and
    show counts the buffer reset); the cost of a region frame of k rectangles, k walks of the tree, with figures and "not
    judged: which is faster". Tests: `TestPartialPresentVerifierReportsAVisibleChangeWithoutAnInvalidation`,
    `TestPartialPresentRandomCellSequencesMatchAModel`, `TestPartialPresentTwoHostsOnOneThreadKeepTheirOwnImages`,
    `TestPartialPresentWholeFrameReasonsCountOnce`, `TestPartialPresentManyClipDependentDrawingsKeepRegionFrames`,
    `TestPartialPresentWholeFrameRequirementRaisedDuringAPaintSurvives`, `TestPartialPresentTransparentContentInCompositionMode`
    and `TestPartialPresentScatteredRectanglesWalkTheTreeOncePerRectangle` (WindowHost suite).
  - Both frame verifiers (the window host's and the embedded one) paint a frame that differs again, into a scratch copy of the
    frame, and check it once more. A difference gone after that repaint is a failure with a report of its own naming its two
    known causes (a paint that changes what the next paint draws; a font face and size first used moments before, observed once
    on 30 November 2026 and not reproduced on demand), counted apart from mismatches; both test programs print the count per
    suite and fail on one. Before, it was excused as a transient and the repaint went into the real back buffer, so a control
    whose paint shows its previous value presented the new value with the verifier and the old one without it. A verifier now
    never changes what a frame presents, and its reference paint also drops the whole-frame requirements a `Paint` raises (a
    show delivered by a message pump), as it drops their invalidations and schedule requests: a Debug program presented a whole
    frame there where Release presented a region frame. The outside check no longer reports content animating from the clock
    between its own frames (a `Grid` busy spinner was reported in 9 or 10 of 12 frames elsewhere): the extent of a control whose
    paint reads the clock in the reference paint while it holds a schedule request is skipped for that frame and counted, so a
    missed invalidation inside it is not seen. Tests: `TestPartialPresentVerifierFailsADifferenceGoneAfterOneRepaint` (the
    negative control), `TestPartialPresentVerifierLeavesThePresentedImageAsWithoutIt`,
    `TestPartialPresentWholeFrameRequirementRaisedDuringAReferencePaintIsDropped` and
    `TestPartialPresentVerifierSkipsContentAnimatingFromTheClock`.
