# Scroll rectangle: move a scrolled viewport's pixels and repaint only what is exposed, 24 December 2026

Status: ACTIVE — **medium priority: to run after performance and motion part 2 is merged, after the audit
simplifications and the older faults.** Created on 24 December 2026 on the developer's decision ("Build it later", in
answer to "Close the scroll item W0.10 with no scroll-specific work built?"). Part 2's scroll item `W0.10` measured
three ways of scrolling and closed with none built, because none reached its budget. The developer decided that the
scroll rectangle is built all the same, after the merge. Nothing is started. A ticked item is implemented; an unticked
item is not.

- **What it is**: when an opaque viewport scrolls and no translucent overlay crosses its edge, the frame moves the
  pixels that the previous frame painted and repaints only the band that the scroll exposes, with the overlays. A
  native window passes `DXGI_PRESENT_PARAMETERS::pScrollRect` and `pScrollOffset` to `Present1`; an embedded view
  copies inside DxUi's own texture during preparation. Today a scroll repaints the whole viewport at every frame.
- **What part 2 measured**: the judged run of 23 December 2026 on `FX9` (1280 by 720, a `Grid` of 100,000 rows beside a
  `Tree` of 10,000) at 120 Hz on the NVIDIA GeForce RTX 5080, five runs of about 1,192 refreshes for each way. With
  `HwndSwapChain`, which the library keeps, a whole repaint missed 2, 2, 2, 3, 3 frames and painted 921,600 pixels a
  frame in 0.81 ms of render time; the scroll rectangle missed 2, 1, 2, 0, 0 and painted 79,287 pixels a frame in 0.66
  ms. The UI thread took 2.79 and 2.70 ms of a frame's 8.33 ms. So the scroll rectangle paints 11.6 times fewer pixels
  and takes 19% off the render time. It does not reach the budget `G6` (0 missed frames): no way did, and in the run of
  20:45 that day, which is not judged, it missed more frames than a whole repaint. The whole record is the item `W0.10`
  of the [part 2 plan](../Done/PerformanceAndMotionPart2_2026-12-13.md); the receipt is in the measurement root under
  `evidence\PerformanceAndMotionPart2_2026-12-13\W0.10\20261223T200632Z-judged\`.
- **Where the prototype is**: the branch `pm/w0-10-onscreen` on `origin`, at `cbd771a3d`. Its last eight commits (from
  `2252d85b3`) hold the three ways behind a test switch (`src/Controls/DxUi.ScrollPrototype.h`,
  `src/Support/ScrollPrototype.Tests.Hooks.h`, the present path of `src/Controls/DxUi.WindowHost.cpp`, the copy of
  `src/Rendering/Embedded.cpp`), their test (`Tests/Controls/Controls.Tests.ScrollPrototype.cpp`), the measurement
  script `performance-scroll.ps1` and the check of its receipt. It stands on `main` of 6 December 2026: it is ported by
  hand onto the code of part 2, not merged. The branch is kept until this plan is done.
- **Priority and start**: medium, below the [audit simplifications](AuditSimplifications_2026-12-22.md), which the
  developer named the next plan to run, and below the [older faults](OlderFaultsFollowUp_2026-12-23.md); above the
  [deferred tests](MotionTestGapsFollowUp_2026-12-23.md). The order is the conductor's proposal and the developer's to
  change. This plan is committed on the part 2 branch so that it merges with that code. No item starts on a `main` that
  lacks that branch.
- **Not in this plan**: the scroll layer (the prototype's third way), which stays slice 7 of `W5.9` in the
  [compositor plan](PerformanceAndMotionCompositor_2026-12-22.md), on hold; `CompositionSwapChain` for the library's
  windows (the developer's decision "Keep HwndSwapChain" stands).
- **Owning contracts**: [the Win32 host](../../Rendering/Rendering_Win32Host.md), which says today that the scroll
  rectangle is not used; [embedded hosting](../../Rendering/Rendering_EmbeddedD3D11.md);
  [validation](../../Testing/Testing_Validation.md).
- **Coordinated plans**: [performance and motion, part 2](../Done/PerformanceAndMotionPart2_2026-12-13.md), which holds the
  measurement; the [compositor plan](PerformanceAndMotionCompositor_2026-12-22.md);
  [remaining work](RemainingWork_2026-11-04.md), the general ledger.

## Items

- [ ] **S1 Port the band path onto the code of part 2, for a native window and for an embedded view.** Size M.
  - **Change**: the prototype's second way becomes the library's scroll path, without its test switch. The conditions
    under which a scroll may move pixels are those the prototype applies, read again at the port: an opaque viewport,
    no translucent overlay across its edge, a step smaller than the viewport. Any other scroll frame is a whole
    repaint, as today.
  - **Gate**: the presented pixels of a band frame equal those of a whole repaint of the same frame (the prototype's
    pixel check, kept as a test), in a native window and in an embedded view, on the hardware adapter and on WARP; the
    suites it touches pass in Debug, in Release and under the sanitizer; an independent review, since it changes the
    present path of every control that scrolls.
- [ ] **S2 State it in the contracts and the documents.** Size S.
  - **Change**: the Win32 host specification's sentence that the scroll rectangle is not used, with the conditions of
    `S1` and the work counters that show a band frame; the embedded hosting specification for the copy;
    `docs/performance.md` where it describes what a scroll repaints; one changelog fragment.
- [ ] **S3 Measure it on screen.** Size S. Needs the developer's agreement before each run.
  - **Change**: the judged run of `performance-scroll.ps1`, ported with `S1`, on `FX9` at 120 Hz: a whole repaint and
    the band, five runs each. It shows a window on the 120 Hz display for about seven minutes and needs a machine with
    no input and no other work.
  - **Gate** (the conductor's proposal, the developer's to change): in the same judged run the band paints fewer pixels
    and takes less render time than a whole repaint, and misses no more frames than it over the five runs. `G6` (0
    missed frames) is recorded as measured, reached or not: part 2 showed that no way reaches it on this machine, so it
    is not a condition here.
  - **Receipt**: in the measurement root, outside the repository, as the developer decided for part 2 on 22 December
    2026; that this decision extends to this plan is the conductor's reading.
