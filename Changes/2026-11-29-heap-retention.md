- Heap retention is measured (performance and motion plan item W9.5; receipt
  `Measurements/PerformanceAndMotion_2026-11-13/W9.5/README.md`). The measurement changes no product behavior (the correction below does), and DxUi still sets no
  heap policy. Every performance fixture receipt now carries a walk of every process heap in each memory sample (live,
  listed free, free-but-committed, committed and reserved bytes, by size class), taken after the run's resource tracker
  was swept and again before it; like private bytes it is advisory and outside the determinism gate. New test probe
  `Tests/Support/Support.Tests.HeapWalk.h`, validated exactly against known allocations; new Embedded tests
  `TestHeapWalkProbeMeasuresKnownAllocations` and `TestFx9AndFx3HeapRetentionAfterWarmup`, new WindowHost tests
  `TestHeapRetentionNativeWindowOnHardware` and `OnWarp` (fresh processes; process entry is recorded by the first
  statement of the test runner). Measured on an RTX 5080, x64 Release, five fresh processes each: free-but-committed
  growth after warm-up is 0.14-0.42 MB on `FX3` (bound 2 MB, met) and 12.0-17.4 MB on `FX9` (NOT MET: a `Tree` scroll
  of region paints fills the host text-layout table to its 2,048 entries, which only a whole paint releases). The native
  window clauses are restated by the developer's decision to keep the device while a window is hidden: a second hide ends
  0.63-0.64 MB above the first (bound 1 MB, met 5 of 5), and idle is 7.2-8.8 MB above the device stack (bound 8 MB, met 3
  of 5), whose own cost, 57.6-58.2 MB on that driver, is recorded and not bounded; as first worded (above pre-show, above
  process entry) they were not met. Releasing a bare device returns about 43 MB, 53 % of its cost, and what stays grows
  from one cycle to the next (receipt, "Releasing the device: measured, not built"). The W9.1 statement that hiding a Grid
  returns about 3 KB was an unswept probe: swept, hiding returns what the cells cost.
  - A long scrolling session no longer grows the host text-layout table to its ceiling (W9.5). A paint of a region only still
    starts no generation of the table, and now ends one for the strings inside its region: each entry records where its
    string's ink is on screen, and an entry that two region paints in a row painted over without drawing it releases its
    layout; a draw resets the count, a region paint elsewhere leaves it, and a whole paint does what it did. On both hosts,
    for region frames, frames that turn whole, frames that paint nothing and captures. Before, the 10 s `Tree` scroll of
    `FX9` filled the table to 2,048 layouts (about 33 MB) and drew 13,068 strings through `DrawText`, and the next whole
    paint left 12.0-17.4 MB of the heap free but committed; now free-but-committed growth after warm-up is -0.12 MB on
    `FX9` and 0.16-1.53 MB on `FX3` (RTX 5080, bound 2 MB, met 5 of 5 each), the scroll draws nothing through `DrawText`
    and creates 4,800 layouts (3,220 before). WARP still exceeds the bound (`FX9` 8.2-11.5 MB, `FX3` 4.9-5.9 MB) by heap
    growth outside DxUi's allocations. `FX11`'s `Tree` animations create more layouts than before (101 against 38 at
    240 Hz) because a sliding row's box height varies in its last bits and each variant is a key; that is not corrected
    here. New counters `text.textLayoutCacheRegionReleases` and `text.textLayoutCacheRegionRemisses`; tests
    `TestRetainedTextLayoutsRegionPaintReleasesWhatLeftItsRegion` and its window-host twin (Rendering suite), the
    same counts with the frame verifiers on and off, and the behaviour before through a test seam as the negative control.
