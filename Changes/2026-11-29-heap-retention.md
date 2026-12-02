- Heap retention is measured (performance and motion plan item W9.5; receipt
  `Measurements/PerformanceAndMotion_2026-11-13/W9.5/README.md`). The measurement changes no product behavior (the correction below does), and DxUi still sets no
  heap policy. Every performance fixture receipt now carries a heap walk in each memory sample (live, listed free,
  free-but-committed, committed and reserved bytes, by size class), taken after the run's resource tracker was swept and
  again before it; like private bytes it is advisory and outside the determinism gate. The test probe
  `Tests/Support/Support.Tests.HeapWalk.h` walks only the heaps whose lock excludes other threads (the process heap and the
  low-fragmentation heaps; `HeapLock` excludes nobody from a heap created with `HEAP_NO_SERIALIZE`), lists the others as
  skipped and in no figure, guards each query, lock, walk and unlock against access faults (a faulted heap is counted, its
  figures dropped, its lock released) and bounds each walk; each sample states the heaps walked, skipped, faulted and
  bounded. In the receipts' processes the three skipped heaps hold 672 B live and 19,664 B free but committed, constant, so
  no growth left the figures. New Embedded tests `TestHeapWalkProbeMeasuresKnownAllocations`,
  `TestHeapWalkWalksOnlyHeapsWhoseLockExcludesOthers` (a fault raised in the walk of a locked heap of the test's own) and
  `TestFx9AndFx3HeapRetentionAfterWarmup`, new WindowHost tests `TestHeapRetentionNativeWindowOnHardware` and `OnWarp`
  (fresh processes; process entry is recorded by the first statement of the test runner). The native window clauses are
  restated by the developer's decision to keep the device while a window is hidden: on an RTX 5080, x64 Release, five fresh
  processes, a second hide ends 0.65-0.92 MB above the first (bound 1 MB, met 5 of 5), and idle is 7.10-8.92 MB above the
  device stack (against the then bound of 8,000,000 B, met 2 of 5), whose own cost, 55.9-57.7 MB on that driver, is
  recorded and not bounded; as first worded (above pre-show, above process entry) they are not met. By the developer's
  decision of 30 November 2026 the gate is judged on the hardware adapter, and by the developer's decision of 2 December
  2026 the idle line is at most 10 MB (10,000,000 B) above the device stack (9 MB from 30 November until then), WARP's
  figures are printed "recorded, not judged" with no verdict, and the three memory figures are printed verdicts that
  fail no test. What fails a test and the receipt commands is a measurement that is not valid: the probe reads nothing
  from a heap it skips (no documented call reads a heap without its serialization; a fixed-size serialized heap holding
  8 MB is in no figure, `TestHeapWalkNamesEveryHeapItSkips`), so every sample and every walk between samples now carries
  the counts of heaps walked, skipped, faulted, bounded and failed, a debugger flag and the identity of the skipped
  heaps, and a run fails when any walk faulted, was bounded or failed, a debugger was attached or the set of skipped
  heaps changed during the run. A fault raised inside a call of `HeapWalk` itself is stated as not covered. Measured
  again on 1 December 2026 with the corrections (RTX 5080, x64 Release, five fresh processes, every run a valid
  measurement): a second hide ends 626,688-753,664 B above the first (met 5 of 5) and idle is 6,991,872-9,207,808 B
  above the device stack (met 3 of 5 against the then bound of 9,000,000 B, 5 of 5 against 10,000,000 B); on WARP,
  recorded, not judged, 10.4-11.6 MB idle. Releasing a bare device returns about 43 MB, 53 % of its cost, and what stays
  grows from one cycle to the next (receipt, "Releasing the device: measured, not built"). The W9.1 statement that
  hiding a Grid returns about 3 KB was an unswept probe: swept, hiding returns what the cells cost.
  - A long scrolling session no longer grows the host text-layout table to its ceiling (W9.5). A paint of a region only still
    starts no generation of the table, and now ends one for the strings inside its region: each entry records where its
    string is on screen, and an entry that two region paints in a row painted over without drawing it releases its
    layout; a draw resets the count, a region paint elsewhere leaves it, and a whole paint does what it did. A place is the
    string's ink cut to where a region paint makes the drawing control paint (the `ScrollPanel` viewports and the extents of
    the controls that clip their text, as the cull compares them), so text cut by a `Tree`, a `Grid` or a viewport is never
    released while a neighbour repaints beside it. A draw that shows none of its string's ink (a row in an overscan, a label
    leaving a viewport by less than a pixel) never moves a place: an entry keeps the place where its ink was last on screen;
    one that has none takes the visible part of the control drawing it, rounded outward so a sliver under one pixel still
    counts; and one whose control has no visible part or cannot be placed (a `PageHost` in a transition) is placed nowhere
    and counts an absence at every region paint that does not draw it. An entry keeps up to two places, and a string drawn by
    two controls far apart leaves each place through region paints of that place; only a union of three places or more that
    no single region rectangle encloses still waits for a whole paint. Only a region frame whose drawing succeeded counts, and
    on a window host only one whose present returned `S_OK`. An earlier form of this rule gave such a sliver an empty place
    that no region paint released: a `ScrollPanel` of 4,000 `Label`s scrolled by fractional steps with region paints only
    grew the table in a straight line, to 85-100 entries after 1,500 steps at 96 and 120 DPI and 59-63 at 144 DPI; it now
    holds 11-12 entries at every step (2.6, 7.3 and 13 DIP, half-pixel steps, a session reversing every 37 steps), on the
    embedded host at 96, 120 and 144 DPI and on a window host in both presentation modes. Before, the 10 s `Tree` scroll of `FX9` filled
    the table to 2,048 layouts (about 33 MB) and drew 13,068 strings through `DrawText`, and the next whole paint left
    12.0-17.4 MB of the heap free but committed; now free-but-committed growth after warm-up is -0.12 MB on `FX9` and
    0.37-0.48 MB on `FX3` (RTX 5080, x64 Release, five fresh processes on 1 December 2026, bound 2 MB, met 5 of 5 each;
    20.2 MB on `FX9` with the region release off), the scroll draws nothing through `DrawText` and creates 4,800 layouts
    (3,220 before). WARP still exceeds the bound (`FX9` 7.7-14.4 MB, `FX3` 5.0-10.0 MB) by heap growth
    outside DxUi's allocations. Cost: an `FX11` `Tree` collapse lays out again the 7 strings its expand drew in the `Tree`'s
    overscan (7 layouts at each rate on both hosts; 0 on the window host with the correction off); an expand creates 6 on both hosts.
    Each table entry grows from 88 to 128 B in Release. New counters `text.textLayoutCacheRegionReleases`,
    `text.textLayoutCacheRegionRemisses` and, for the draws that show no ink, `text.textLayoutCachePlaceKept`,
    `text.textLayoutCachePlacedByControl` and `text.textLayoutCachePlacedNowhere` (each test program prints their totals per
    suite as `[W9.5-PLACE]`); tests `TestRetainedTextLayoutsRegionPaintReleasesWhatLeftItsRegion`,
    `TestRetainedTextLayoutsClippedTextStaysWhileANeighbourRepaints` (a scene per text-clipping control: `Tree`, `Grid` cut
    at its edge and by its column, `TextField` scrolled sideways, `ComboBox`, `RichTextEditor`, `TabControl`, nested
    `ScrollPanel`s, a scale, a translation and an application control that clips), `TestRetainedTextLayoutsRowsDrawnOutsideAViewportStayBounded`,
    `TestRetainedTextLayoutsScrolledLabelsStayBoundedAt96Dpi` (and at 120 and 144 DPI, and
    `TestRetainedTextLayoutsReversingScrolledLabelsStayBounded`: 1,500 steps each), `TestRetainedTextLayoutsLongRegionSessionsStayBounded`,
    `TestRetainedTextLayoutsFailedRegionFrameReleasesNothing`, `TestRetainedTextLayoutsStringAtTwoPlacesLeavesByRegionsOfEach`
    and the window-host twins, split by presentation mode or session so that each stays well inside the runner's deadline
    (`TestRetainedTextLayoutsWindowLabelsScrolledBy2Point6DipStayBounded` and the other window `Labels` sessions: 600 steps,
    both presentation modes; `TestRetainedTextLayoutsWindowTreeWheelSessionStaysBoundedOnHwndSwapChain` and the other window
    sessions: 400 steps; `TestRetainedTextLayoutsWindowTextCutByTextControlsStaysOnHwndSwapChain` and the other clipped window
    scenes) (Rendering suite), with the behaviour before through a test seam as the negative control.
