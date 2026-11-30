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
  device stack (bound 8,000,000 B, met 2 of 5; against 8 MiB also 2 of 5), whose own cost, 55.9-57.7 MB on that driver, is
  recorded and not bounded; as first worded (above pre-show, above process entry) they are not met. Releasing a bare device
  returns about 43 MB, 53 % of its cost, and what stays grows from one cycle to the next (receipt, "Releasing the device:
  measured, not built"). The W9.1 statement that hiding a Grid returns about 3 KB was an unswept probe: swept, hiding
  returns what the cells cost.
  - A long scrolling session no longer grows the host text-layout table to its ceiling (W9.5). A paint of a region only still
    starts no generation of the table, and now ends one for the strings inside its region: each entry records where its
    string is on screen, and an entry that two region paints in a row painted over without drawing it releases its
    layout; a draw resets the count, a region paint elsewhere leaves it, and a whole paint does what it did. A place is the
    string's ink cut to where a region paint makes the drawing control paint (the `ScrollPanel` viewports and the extents of
    the controls that clip their text, as the cull compares them), so text cut by a `Tree`, a `Grid` or a viewport is never
    released while a neighbour repaints beside it. A string drawn wholly outside that bound (a row in an overscan) is placed
    at the visible part of the control drawing it, so it is released once that control repaints without it and never by a
    neighbour's repaint; when that control cannot be placed (a `PageHost` in a transition) the string waits for a whole
    paint. Only a region frame whose drawing succeeded counts, on both hosts. Before, the 10 s `Tree` scroll of `FX9` filled
    the table to 2,048 layouts (about 33 MB) and drew 13,068 strings through `DrawText`, and the next whole paint left
    12.0-17.4 MB of the heap free but committed; now free-but-committed growth after warm-up is -0.49 to -0.12 MB on `FX9`
    and 0.39-1.54 MB on `FX3` (RTX 5080, bound 2 MB, met 5 of 5 each), the scroll draws nothing through `DrawText` and
    creates 4,800 layouts (3,220 before). WARP still exceeds the bound (`FX9` 7.7-14.4 MB, `FX3` 5.0-10.0 MB) by heap growth
    outside DxUi's allocations. Cost: on the window host an `FX11` `Tree` collapse lays out again the 7 strings its expand
    drew in the `Tree`'s overscan (7 layouts at each rate, 0 with the correction off); an expand creates 6 on both hosts.
    Each table entry grows from 88 to 112 B in Release. New counters `text.textLayoutCacheRegionReleases` and
    `text.textLayoutCacheRegionRemisses`; tests `TestRetainedTextLayoutsRegionPaintReleasesWhatLeftItsRegion`,
    `TestRetainedTextLayoutsClippedTextStaysWhileANeighbourRepaints`, `TestRetainedTextLayoutsRowsDrawnOutsideAViewportStayBounded`
    and the window-host twins of the first two (Rendering suite), with the behaviour before through a test seam as the negative control.
