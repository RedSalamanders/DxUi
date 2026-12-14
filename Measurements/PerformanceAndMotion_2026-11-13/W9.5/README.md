# W9.5 heap retention: receipt

Plan item `W9.5` of the [performance and motion plan](../../../Specs/Plans/Done/PerformanceAndMotion_2026-11-13.md).
Contract: [performance and resources, "Heap retention"](../../../Specs/Core/Core_PerformanceAndResources.md#heap-retention).

- Hardware adapter: NVIDIA GeForce RTX 5080, driver 32.0.16.1714. WARP: "Microsoft Basic Render Driver".
- Build: x64 Release, the figures of record (MSVC 19.52.37032, Windows build 26300). Every receipt in `receipts/` was
  measured again on 2 December 2026 from binaries built from the committed sources of `1397478c7`, which holds the W9.5
  corrections of 30 November and 1 December 2026, except the window receipt of section 3a
  (`fx13-window-heap-retention-x64-release.json`), measured again the same day from `533c4142d`, the restatement of its idle
  bound to 10 MB, the only receipt here that prints that bound; each JSON carries the SHA-256 of its inputs, computed after
  the run (how, in [receipts](receipts/README.md)). Section 1's table "before the correction" and section 5 (Debug, ASan Debug) were
  measured earlier, on the first W9.5 tree, and are kept as measured. No other build or test of this work ran during the
  runs, but the machine was not reserved (its user could be at the desktop): wall times are not judged; memory figures are.
- The measurement changes no product behaviour; the correction of section 1a does. DxUi sets no heap policy (no
  `HeapSetInformation`, `HeapCompact` or private heap in `src`): the process heap's policy is the application's.
- The probe: `Tests/Support/Support.Tests.HeapWalk.h` (method and validation in section 4). Raw evidence:
  [receipts](receipts/README.md).

## Gate

The developer's decision of 29 November 2026 on this measurement: the device is kept while a window is hidden, as it is while
one is minimized (`W9.2`), and clauses 2 and 3 are restated (plan item `W9.5`, "Restated"; the `G13` row). Clause 1 is
unchanged.

| Clause | Figure (x64 Release, five fresh processes) | Bound | Verdict |
| --- | --- | --- | --- |
| 1. `FX9` 10 s: free-but-committed growth after warm-up, after the correction (section 1a) | hardware -117,984 to 78,272 B | 2,000,000 B | met in 5 of 5 |
| 1. `FX3`: the same, after the correction | hardware 370,192 to 464,032 B | 2,000,000 B | met in 5 of 5 |
| 1. `FX9`, the same binary with the correction off (`RegionKeep`, one run) | hardware 14,479,648 B | 2,000,000 B | **NOT MET** |
| 1. `FX9`, before the correction (first W9.5 tree, five runs) | hardware 11,972,304 to 17,405,216 B | 2,000,000 B | **NOT MET** |
| 1. `FX3`, before the correction (first W9.5 tree) | hardware 138,448 to 423,568 B | 2,000,000 B | met |
| 2, restated. hardware `FX13`: after the second hide, private bytes within 1 MB of after the first hide | 643,072 to 897,024 B | 1,000,000 B | met in 5 of 5 |
| 3, restated. idle native window, private above its device stack at 1080p (`G13`) | hardware 7,970,816, 7,204,864, 7,761,920, 8,245,248 and 7,057,408 B | 10,000,000 B (9,000,000 B until 2 December 2026) | met in 5 of 5 |
| the device stack's own cost (recorded, not bounded) | hardware 57,774,080 to 58,785,792 B; WARP 2,134,016 to 2,514,944 B | none | recorded |
| 2, original. hardware `FX13`: after hide, private bytes within 1 MB of pre-show | 64,184,320 to 66,351,104 B above pre-show | 1,000,000 B | **NOT MET** |
| 3, original. idle native window, private above process entry at 1080p (`G13`) | hardware 65,130,496 to 67,313,664 B | 8,000,000 B | **NOT MET** |

WARP, recorded and not judged, beside the hardware figures: clause 1 after the correction `FX9` 8,100,336 to 9,430,400 B
and `FX3` 4,996,528 to 5,694,896 B (above 2,000,000 B: WARP's own heap use in the walked heaps, section 1a); the same binary
with the correction off `FX9` 40,140,416 B (one run); before it, on the first tree, `FX9` 37,666,384 to 45,578,416 B and
`FX3` 4,572,768 to 5,773,792 B; restated clause 2 16,384 to 1,359,872 B (3 of 5 within 1,000,000 B), restated clause 3
11,436,032 to 12,390,400 B (0 of 5 within 10,000,000 B); original clauses: after hide 6,598,656 to 7,577,600 B above
pre-show, idle 14,012,416 to 15,183,872 B above entry. Every value follows; the restated clauses in
[section 3a](#3a-the-restated-clauses-2-and-3).

What the probe walks moved: it now walks only the heaps whose lock excludes other threads (section 4). In every sample of
these runs the process lists 5 heaps, walks 2 (the process heap and one low-fragmentation heap) and skips 3, none faulted,
bounded or failed. Shown with the old walk of the skipped heaps (one `FX9` and one `FX3` run on each adapter, a local
build of this tree with every skipped heap walked as the first probe did, not a receipt): the three skipped heaps hold 0,
288 and 384 B live and 4,096, 7,840 and 7,728 B free but committed, the same in every walk of each run (134 in `FX9`, 37
in `FX3`). So 19,664 B left the free-but-committed figure and 0 B left its growth after warm-up on either adapter: no
verdict above changed because bytes moved out of view, and WARP's growth is not in a skipped heap.

The private-byte lines (clauses 2 and 3, restated and original, and the device stack's cost) are process private bytes and
do not depend on the heap walk.

The gate tests report these figures and do not fail on a NOT MET verdict, as W9.2's video memory gates do; they assert
the method (a warm-up baseline and later points, every listed heap walked or skipped and none faulted, bounded or
failed, each child on the adapter it asked for).

## 1. Clause 1: free-but-committed growth after warm-up

This section is the measurement before the correction, on the first W9.5 tree (29 November 2026, the first probe, which
walked every heap), kept as measured: its binaries and receipts are not this tree's. Section 1a has the figures of this
tree.

Measured as: free-but-committed bytes (committed heap bytes not holding a live block or its header) at every point after
the warm-up phase, each measured phase's end and a heap walk every 20 steps, minus the figure after warm-up; the clause
figure is the largest. Embedded host, default variants, one fixture per fresh process
(`--heap-retention-receipt <adapter> <dir> FX9|FX3`). Run in one process after `FX9`, `FX3` starts from the heap `FX9`
left (16.7 MB free at its baseline in a Debug run), so the suite test's in-process figures are not the clause's: in the
Release Embedded suite, after the earlier tests, both fixtures start from about 115 MB free-but-committed and read 1.7 MB
(`FX9`) and -0.6 MB (`FX3`) on WARP, because the heap reuses free space it already holds.

| Fixture, adapter | Run 1 | Run 2 | Run 3 | Run 4 | Run 5 | Spread | Verdict |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| `FX9`, hardware | 16,820,640 | 11,972,304 | 17,405,216 | 15,735,216 | 16,144,160 | 5,432,912 | **NOT MET** |
| `FX3`, hardware | 384,640 | 423,568 | 365,264 | 138,448 | 307,168 | 285,120 | met |
| `FX9`, WARP | 43,533,024 | 45,578,416 | 37,666,384 | 38,230,944 | 44,885,024 | 7,912,032 | **NOT MET** |
| `FX3`, WARP | 5,773,792 | 4,987,984 | 4,994,784 | 4,572,768 | 4,765,792 | 1,201,024 | **NOT MET** |

In every `FX9` run the peak is the walk at step 19 of `tree-keys`, the phase after the 10 s `Tree` scroll.

### Where FX9's growth comes from

`FX9`, hardware, run 1 (the other runs agree; the receipt has every sample):

| Sample | Heap live | Free-but-committed | Committed | Retained-cache entries |
| --- | ---: | ---: | ---: | ---: |
| after warm-up | 18.1 MB | 2.07 MB | 20.4 MB | 144 |
| after the 10 s `Grid` scroll | 21.0 MB | 1.62 MB | 22.9 MB | 145 |
| after the 10 s `Tree` scroll | 57.7 MB | 2.93 MB | 61.4 MB | 2,162 |
| after `tree-keys` (the `Tree` takes focus) | 22.5 MB | 18.4 MB | 41.3 MB | 227 |

- The `Grid` scroll adds no free-but-committed bytes (0.44 MB below the baseline at its end): the churn that `W2.1`,
  `W2.8` and `W9.4` removed is gone there.
- The `Tree` scroll fills the host's text-layout table, `ControlHost._textLayoutCache` (`W2.1`), to its ceiling of 2,048
  entries: 2,020 misses, then 13,068 draws through `DrawText` because the table is full. Heap live grows by 36.8 MB,
  33.0 MB of it in the 8-16 KB size class (33,850,107 B in that class at the end of the scroll, against 803,579 B after
  the `Grid` scroll), the size of one retained DirectWrite layout.
- The table is meant to hold the strings of the last paint. It does not here: a paint of a region only (`W4.10`) starts no
  generation (`TextLayoutCacheAccess::BeginPaint`, `src/Controls/DxUi.WindowHost.cpp`), and every `Tree` scroll frame is a
  region paint, so no entry is released until a whole paint. The first whole paint, at `tree-keys`, releases about 2,000
  layouts at once, and the heap keeps their pages committed: 18.4 MB free-but-committed.
- Experiment, same binary, the table's test seam set before the first phase (`TableLimit=<n>`, `TableOff`), hardware,
  three fresh processes each:

  | Table | Clause 1 figure | `Tree` scroll: layouts created, `DrawText` draws, table hits | C++ allocations |
  | --- | --- | --- | ---: |
  | as shipped (2,048 entries) | 11,972,304 to 17,405,216 B, NOT MET | 3,220, 13,068, 19,717 | 35,693 |
  | 256 entries | 2,238,912, 2,133,904, 2,236,384 B, NOT MET | 1,428, 28,005, 6,572 | 33,898 |
  | 64 entries | -117,984 B in all three, met | 1,236, 29,608, 5,161 | 33,704 |
  | off | -118,544, -118,560, -83,536 B, met | 1,200, 34,805, 0 | 33,673 |

  The heap figure follows the table. What a smaller table costs is more `DrawText` draws, each of which lays its string
  out again; their CPU time is not measured here (shared machine). Measured again on this tree, where the correction is
  in, three fresh processes each: on hardware 256 entries -117,984 B in all three, 64 entries -118,656 to -117,984 B, off
  -118,544 B in all three, all met: with the correction the table's size no longer moves the figure; on WARP, recorded,
  256 entries 8,363,312 to 9,176,352 B, 64 entries 8,907,344 to 10,097,552 B, off 6,964,496 to 9,489,888 B
  (`receipts/runs-x64-release.txt`, `exp-` lines).
- WARP adds its own: on WARP the same scroll ends with heap live 94.3 to 101.3 MB (hardware 57.7 MB), and `FX3`, which
  grows at most 0.42 MB on hardware, grows 4.6 to 5.8 MB on WARP from its first wheel phase, in 1-8 KB blocks. Binary and
  scene are the same, so the difference is WARP's rendering memory in the process heap.

## 1a. Clause 1 after the correction of the host text layout table

The cause found above is corrected (the W9.5 correction, [retained text layouts](../../../Specs/Core/Core_PerformanceAndResources.md#retained-text-layouts)):
a region paint still starts no generation of the host's text layout table, and now ends one for the strings inside its
region. Every entry records where its string's ink is on screen (device pixels of the view, joined when the same entry is
drawn at more than one place), cut to where a region paint makes the drawing control paint: the `ScrollPanel` viewports and
the own extents of the clipping controls it is inside, the same box under the same transform as the cull, rounded inward.
A draw whose ink that bound cuts off entirely records instead the visible part of the drawing control (its extent mapped
through its ancestors, cut to the bound, rounded inward); when the control has none or cannot be mapped (a `PageHost` in a
transition) the place stays empty and no region paint releases the entry. At the end of a region paint that painted all
its rectangles and whose `EndDraw` succeeded, an entry it did not draw whose
place is gone (enclosed by one rectangle, or met by one for an entry drawn at one place only) counts an absence, and is
released at its second absence in a row: a region paint that does not paint over its place neither counts nor resets it, and
a draw resets it. The table's ceiling, its key and what a whole paint does are unchanged. The figures before the correction
above are kept as they were measured.

Measured again on 2 December 2026, x64 Release, this tree (`1397478c7`), the same command and method as section 1 (one
fixture per fresh process, five per fixture and adapter) with the probe of section 4; every line in
`receipts/runs-x64-release.txt`:

| Fixture, adapter | Run 1 | Run 2 | Run 3 | Run 4 | Run 5 | Verdict | Same binary, correction off (`RegionKeep`) | Before the correction (first tree) |
| --- | ---: | ---: | ---: | ---: | ---: | --- | --- | --- |
| `FX9`, hardware | -117,984 | -117,984 | -117,984 | -117,984 | 78,272 | met in 5 of 5 | 14,479,648, NOT MET | 11,972,304 to 17,405,216, NOT MET |
| `FX3`, hardware | 370,192 | 419,792 | 424,576 | 464,032 | 424,496 | met in 5 of 5 | not run | 138,448 to 423,568, met |
| `FX9`, WARP | 8,100,336 | 9,430,400 | 9,393,536 | 9,327,200 | 8,611,904 | recorded, not judged (above 2,000,000) | 40,140,416, recorded | 37,666,384 to 45,578,416, NOT MET |
| `FX3`, WARP | 5,387,152 | 5,231,104 | 5,694,896 | 4,996,528 | 5,576,976 | recorded, not judged (above 2,000,000) | not run | 4,572,768 to 5,773,792, NOT MET |

- Every sample of every run lists 5 heaps, walks 2, skips 3, and counts none faulted, bounded or failed (the gate test
  asserts this of every memory sample). What the skipped heaps held is in the gate section: 19,664 B, constant.
- Hardware `FX9`: the peak is at the end of `hover`, before any scroll, in four runs (below the baseline), and at step 19
  of the `Grid` scroll in run 5 (78,272 B); the 10 s `Tree` scroll adds none. During it the table releases 3,594 layouts at
  the region paints that scrolled their strings out. Sensitivity, same binary: with the region release off (`RegionKeep`)
  the figure is 14,479,648 B on hardware and 40,140,416 B on WARP, so the probe as it is now still sees the retention this
  item removes.
- WARP `FX9`, shown (run 1 of each adapter, this tree): the fixture runner's `trackedLiveBytes` (live C++ bytes through the
  test executable's counting `operator new` since the scene build: every C++ allocation of DxUi and of the test, not a
  system component's `HeapAlloc`) is 92,154 B after the `Grid` scroll and 93,946 B after the `Tree` scroll on both adapters
  alike, and the table's counters of the `Tree` phase are the same on both; over that phase the walked heaps' live bytes
  stay flat on hardware (21,416,515 to 21,475,736 B) and grow by 52.7 MB on WARP (16,915,126 to 69,592,180 B; run 2: 17.3
  to 69.6 MB). The growth is in the walked heaps, is not DxUi's allocations, and happens only on the software adapter; that
  it is WARP's rasterizer rather than another component of the WARP path is inferred. The WARP `FX9` peaks fall at the end
  of `tree-keys` in all five runs; `FX3` on WARP, where the table does nothing, shows the same kind of growth (section 1),
  here 5.00 to 5.69 MB. WARP is above the bound under the first probe's walk and under this one alike: the walk changed
  none of its bytes.
- `FX3` does not scroll text by region paints: its table counters are equal with and without the correction (below). Its
  hardware runs read 370,192 to 464,032 B; its text work is the same in all five.

### Re-layouts against the table as shipped

The same binary with the correction switched off by a test seam (`--heap-retention-receipt Hardware <dir> FX<N> RegionKeep`
on the embedded host, `--fixture-receipt FX<N> <out> RegionKeep` on the window host, WARP), one run each; the counters are
deterministic. Per phase, corrected / correction off: `DrawText` re-layouts (`resources.implicitTextLayout.created`) and text
layouts created (`resources.textLayout.created`). Every phase not listed is equal in both (all phases of `FX3`, `FX5` and
`FX1` on both hosts and of `FX12` on both hosts, `value` included; `FX11` except its `Tree` phases, and its `Tree` phases on
the embedded host in layouts created). The whole comparison is in `receipts/text-work-x64-release.txt`.

| Fixture, host | Phase | `DrawText` re-layouts | Layouts created | Region releases | Re-misses at the same place |
| --- | --- | ---: | ---: | ---: | ---: |
| `FX9`, embedded | `tree` (10 s scroll) | 0 / 13,068 | 4,800 / 3,220 | 3,594 | 0 |
| `FX9`, embedded | `tree-keys` | 0 / 0 | 80 / 105 | 80 | 0 |
| `FX11`, embedded | `tree-expand` at 30, 60, 144, 240 Hz | 0 / 0 | 6 / 6 at each rate | 2 at each rate | 0 |
| `FX11`, embedded | `tree-collapse` at 30, 60, 144, 240 Hz | 0 / 0 | 7 / 7 at each rate | 0 | 0 |
| `FX11`, window | `tree-expand` at 30, 60, 144, 240 Hz | 0 / 0 | 6 / 6 at each rate | 7 at each rate | 0 |
| `FX11`, window | `tree-collapse` at 30, 60, 144, 240 Hz | 0 / 0 | 7 / 0 at each rate | 0 | 0, 0, 2, 2 |

What the rises are:
- `FX9` `tree`: strings scrolled out are released and laid out again when the scroll brings them back; none returned to
  the place it was released from (0 re-misses), so none was released while on screen. The shipped table kept them until it
  was full and then drew 13,068 strings through `DrawText`, each a layout of its own: the scroll's layout work is 4,800
  against 16,288.
- `FX11` on the window host: the expand releases the 6 rows it drew in the `Tree`'s overscan below its edge and the
  chevron's other glyph (7 region releases), and the collapse, which brings them back into view, lays those 7 out again.
  With the correction off the collapse finds them still retained (0). The float-key cause recorded here earlier (a sliding
  row's box height in its last bits) is gone since `W6.3`: an expand creates 6 layouts on both hosts at every rate, with the
  correction on and off.

A draw whose ink lies wholly outside the place bound (rows a control draws in an overscan beyond a viewport or its own
edge): `FX9`, `FX3` and `FX12` make none (counted with a local counter, not committed), so the walk up from the drawing
control that places it costs them nothing; `FX11` makes 3 to 34 per `Tree` phase (287 on the embedded host, 269 on the
window host, all phases). Its rule, the drawing control's visible part, against the two rules tried before it, in the
scenes of the Rendering suite (`TestRetainedTextLayoutsClippedTextStaysWhileANeighbourRepaints`, its window twin and
`TestRetainedTextLayoutsRowsDrawnOutsideAViewportStayBounded`), each run on this tree with the rule switched by a local
build:

| Scene | Never released by a region paint ("kept") | Released after two region paints that do not draw it ("covered") | The drawing control's visible part (built) |
| --- | --- | --- | --- |
| strings a `ScrollPanel` strip draws below its viewport, a neighbour outside the `ScrollPanel` repainting twice per cycle, 30 cycles (embedded 100 and 150 %, window hwnd and composition) | 0 releases, 0 created again | 150 releases, 150 created again (fails) | 0, 0 |
| the same strip beside a blinking caret in the same `ScrollPanel`, the strip not painting between blinks (embedded 100 and 150 %) | 0, 0 | 145, 145 (fails) | 0, 0 |
| the same strip beside a repainting control in the same `ScrollPanel` (embedded; window hwnd and composition) | 0, 0 | 150, 150 (fails) | 0, 0 |
| a strip in a scrolled `ScrollPanel` drawing three rows above and three below its viewport, 80 region steps through ever new strings: entries resident after step 20 and after step 80 | 31 and 91, growing by one a step (fails) | 12 and 12, 79 releases | 12 and 12, 79 releases |
| `FX11` window host, `tree-collapse` layouts created at 30, 60, 144, 240 Hz | 6, 6, 5, 5 | 7, 7, 7, 7 | 7, 7, 7, 7 |
| `FX11`, `tree-expand` layouts created, both hosts, every rate | 6 | 6 | 6 |

Every other scene of those tests (`Tree` labels, `Grid` cells, carets beside them, 100 and 150 %, right to left, both
hosts) is at 0 releases under all three rules, with the same pixels with the region release on and off.

Cost, not judged in time (shared machine): each entry holds 23 B of fields for the correction (its place, 16 B; the paint
that last drew it, 4 B; its absences and two flags, 1 B each), which grow the entry from 88 to 112 B in Release
(`sizeof`, read from the x64 Release build: 112 B; 24 B more, one of them padding; 128 B since the corrections of
1 December 2026, which gave an entry a second place); each draw through the table reads the
target's transform once and cuts its place to the bound; a draw with no visible ink also maps its control's extent up
through its ancestors; a completed region frame walks the table once.

## 2. Clause 2 as first worded: after hide, private bytes within 1 MB of pre-show

The original clause, measured before the restatement on the first W9.5 tree and kept as measured (the restated clause,
and this tree's figure of the original one, are in section 3a).

Measured as: a fresh process builds the `FX13` application on a native `WindowHost` (HwndSwapChain), sizes its window to a
1920x1080 client off every monitor without showing it ("pre-show", the `built` step), creates the device stack and chain
(`PrimeForShow`, `device`), presents the first frame through the host's show path (`RenderInitialFrameForShow`, then the
window is shown with `SWP_SHOWWINDOW | SWP_NOACTIVATE` at the bottom of the z-order), waits 5 s on its messages, hides it
(`SW_HIDE`) and waits 2 s. The figure is private bytes after the hide minus pre-show. The activation guard is installed in
every child; no window took activation.

| Figure | Run 1 | Run 2 | Run 3 | Run 4 | Run 5 | Spread |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| hardware: hidden minus pre-show (clause 2) | 64,606,208 | 64,831,488 | 66,015,232 | 65,064,960 | 66,093,056 | 1,486,848 |
| hardware: hidden minus the `device` step | 7,143,424 | 7,495,680 | 7,458,816 | 7,217,152 | 7,385,088 | 352,256 |
| hardware: second hide minus first hide | 671,744 | 675,840 | 929,792 | 671,744 | 761,856 | 258,048 |
| WARP: hidden minus pre-show | 7,573,504 | 7,049,216 | 7,569,408 | 7,720,960 | 6,889,472 | 831,488 |
| WARP: hidden minus the `device` step | 5,410,816 | 4,743,168 | 5,156,864 | 5,480,448 | 4,542,464 | 937,984 |
| WARP: second hide minus first hide | 753,664 | 1,683,456 | 77,824 | 151,552 | 303,104 | 1,605,632 |

Clause 2 on hardware: **NOT MET** in every run, by about 64 MB. Beside it, as separate figures and not as the clause: on
hardware a second show-and-hide cycle ends within 1 MB of the first hide in every run (671,744 to 929,792 B); on WARP in
four runs of five.

## 3. Clause 3 as first worded: idle native window, private above process entry

The original clause, measured before the restatement on the first W9.5 tree and kept as measured (the restated clause,
and this tree's figure of the original one, are in section 3a).

Measured as: private bytes after the 5 s idle wait minus private bytes at process entry, the first statement of the test
runner's `wmain`, before any DxUi call of the runner (DLL loading and static initialization are done by then, as for any
application). Medians of five fresh processes, with min and max of private bytes where they matter.

| Step | Hardware private | Hardware heap committed | Local video | WARP private | WARP heap committed |
| --- | --- | ---: | ---: | --- | ---: |
| entry | 2,973,696 (2,961,408-2,994,176) | 425,984 | 0 | 2,981,888 (2,965,504-2,998,272) | 434,176 |
| command (failure host installed) | 3,080,192 | 438,272 | 0 | 3,088,384 | 458,752 |
| guard (activation guard) | 3,088,384 | 446,464 | 0 | 3,108,864 | 458,752 |
| built (`FX13` tree and window, not shown) | 3,248,128 | 544,768 | 0 | 3,268,608 | 565,248 |
| device (stack and chain, nothing presented) | 61,112,320 (60,579,840-61,956,096) | 10,342,400 | 8,843,264 | 5,545,984 | 4,759,552 |
| presented (first frame shown) | 68,878,336 | 12,419,072 | 18,309,120 | 16,887,808 | 11,776,000 |
| idle 5 s | 68,878,336 (68,558,848-70,021,120) | 12,419,072 | 18,309,120 | 16,994,304 (15,831,040-17,080,320) | 11,849,728 |
| hidden | 68,329,472 | 12,419,072 | 9,150,464 | 10,842,112 | 8,921,088 |

| Clause 3 figure | Run 1 | Run 2 | Run 3 | Run 4 | Run 5 | Spread | Verdict |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| hardware | 65,564,672 | 65,794,048 | 66,969,600 | 65,904,640 | 67,043,328 | 1,478,656 | **NOT MET** |
| WARP | 14,086,144 | 14,028,800 | 13,332,480 | 14,106,624 | 12,849,152 | 1,257,472 | **NOT MET** |

### Where the bytes are

- DxUi's objects before any device are small: from `guard` to `built` (the `FX13` tree, its host and its window) private
  bytes rise 159,744 B (medians) on both adapters.
- On hardware the `device` step adds about 57.9 MB, of which about 9.8 MB is heap and the rest private memory outside every
  heap. The attribution experiment without DxUi (`--heap-retention-bare`, no window, five fresh processes) shows that this is
  what creating the Direct3D 11 device costs any application on this driver:

  | Bare step (no DxUi, no window) | Hardware private (median) | WARP private (median) |
  | --- | ---: | ---: |
  | guard | 3,096,576 | 3,092,480 |
  | `D3D11CreateDevice` (BGRA) | 57,724,928 | 4,014,080 |
  | + Direct2D device and context | 58,920,960 | 4,423,680 |
  | + DirectWrite factory, one layout | 59,035,648 | 4,562,944 |
  | + two 1920x1080 B8G8R8A8 targets, one draw | 82,964,480 | 22,044,672 |
  | idle 5 s | 84,422,656 | 22,745,088 |

  `D3D11CreateDevice` alone adds 54,276,096 to 55,803,904 B on hardware (five runs) and about 0.92 MB on WARP. On this
  hardware no Direct3D 11 window, DxUi's or another, is within 8 MB of process entry; the line can be met there only by not
  creating a hardware device.
- From `device` to idle a DxUi window adds about 7.8 MB on hardware: the first frame (the chain's first use, Direct2D and
  driver state; heap committed rises 2.1 MB). Two plain 1080p targets and one draw add 23.9 MB in the bare experiment, so
  DxUi's swap-chain path costs less than that.
- On WARP the first frame adds about 11.3 MB (WARP renders in the process heap: heap committed +7.0 MB), and the hide
  returns about 6.2 MB of it.
- On hardware the hide returns about 0.55 MB of private bytes and the whole chain of video memory (W9.2: 18,309,120 to
  9,150,464 B). What stays is the device (the developer's decision of 29 November 2026, made for video memory: "Keep the
  device") and the first frame's state.

## 3a. The restated clauses 2 and 3

Measured again on 2 December 2026 after the restatement of the idle bound, x64 Release, binaries built from `533c4142d`,
five fresh processes per adapter, by the same child as sections 2 and 3 with one more sample point
(`DxUi.ControlTests.exe --heap-retention <out> 5 5 --no-activate`; receipt `receipts/fx13-window-heap-retention-x64-release.json`;
every run a valid measurement). The set of five taken earlier that day on `1397478c7`, before the restatement, read
9,379,840, 8,904,704, 7,991,296, 8,126,464 and 8,118,272 B on hardware (in the history of that receipt). The sample points,
the same in every run:

- `entry`: the first statement of the runner's `wmain`;
- `built`: the `FX13` application built on a `WindowHost`, its window sized to a 1920x1080 client off every monitor, not shown;
- `stack`: the host's device stack and nothing more (the test-only `PresentedFrameAccess::EnsureDeviceStackForTest`, which
  calls the host's own `EnsureDeviceIndependentResources` and `EnsureDeviceResources`). What exists then: the thread's shared
  Direct3D 11 device and immediate context, Direct2D factory and device and DirectWrite factory, and the host's own Direct2D
  device context and brush cache; no swap chain, no target bitmap, no frame;
- `device`: `PrimeForShow`, the window's swap chain and its target as well, nothing presented;
- `presented`: the first frame presented through the host's show path; `idle`: 5 s later;
- `hidden`, `reshown`, `rehidden`: the first hide (2 s), the second show (until it presents, then 1 s), the second hide (2 s).

| Figure | Run 1 | Run 2 | Run 3 | Run 4 | Run 5 | Verdict |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| hardware, restated clause 3: idle minus `stack` (bound 10,000,000 B, as the test and the receipt's `boundsBytes` state it) | 7,970,816 | 7,204,864 | 7,761,920 | 8,245,248 | 7,057,408 | met in 5 of 5 |
| the same against 8,388,608 B (8 MiB), for information | | | | | | met in 5 of 5 |
| hardware, restated clause 2: `rehidden` minus `hidden` (bound 1,000,000 B) | 774,144 | 897,024 | 761,856 | 774,144 | 643,072 | met in 5 of 5 |
| hardware, the device stack's own cost: `stack` minus `built` | 57,774,080 | 58,650,624 | 58,642,432 | 58,785,792 | 57,806,848 | recorded |
| WARP, restated clause 3 (recorded, not judged) | 11,595,776 | 11,517,952 | 11,530,240 | 11,436,032 | 12,390,400 | 0 of 5 within 10,000,000 B |
| WARP, restated clause 2 (recorded, not judged) | 446,464 | 1,359,872 | 1,318,912 | 700,416 | 16,384 | 3 of 5 within 1,000,000 B |
| WARP, the device stack's own cost | 2,134,016 | 2,318,336 | 2,486,272 | 2,330,624 | 2,514,944 | recorded |
| hardware, original clause 3: idle minus `entry` | 66,015,232 | 66,125,824 | 66,682,880 | 67,313,664 | 65,130,496 | NOT MET (0 of 5) |
| hardware, original clause 2: `hidden` minus `built` | 65,064,960 | 65,175,552 | 65,855,488 | 66,351,104 | 64,184,320 | NOT MET (0 of 5) |

The bound of the idle line is the developer's: 10,000,000 B by the decision of 2 December 2026 (9,000,000 B from 30 November
until then; the reason in [the contract](../../../Specs/Core/Core_PerformanceAndResources.md#heap-retention)), judged on the
hardware adapter, the bound the test and the receipt use; beside it, for information, 8,388,608 B. The line is private bytes
and does not depend on the heap walk.

### The idle line by step

Private bytes added by each step between the sample points (in brackets the process heaps' committed bytes); the judged figure
is the sum of the last three.

| Run | `built` to `stack` | `stack` to `device` | `device` to `presented` | `presented` to idle 5 s | judged |
| --- | ---: | ---: | ---: | ---: | ---: |
| hardware 1 | 57,774,080 (9,846,784) | 0 (0) | 7,970,816 (2,125,824) | 0 (0) | 7,970,816 |
| hardware 2 | 58,650,624 (9,678,848) | 0 (0) | 7,204,864 (1,691,648) | 0 (0) | 7,204,864 |
| hardware 3 | 58,642,432 (9,510,912) | 0 (0) | 7,761,920 (2,293,760) | 0 (0) | 7,761,920 |
| hardware 4 | 58,785,792 (9,535,488) | 0 (0) | 8,245,248 (2,613,248) | 0 (0) | 8,245,248 |
| hardware 5 | 57,806,848 (10,006,528) | 0 (0) | 7,057,408 (1,732,608) | 0 (0) | 7,057,408 |
| WARP 1 | 2,134,016 (3,284,992) | 69,632 (0) | 11,526,144 (8,956,656) | 0 (0) | 11,595,776 |
| WARP 2 | 2,318,336 (4,059,136) | 57,344 (0) | 11,456,512 (8,280,816) | 4,096 (0) | 11,517,952 |
| WARP 3 | 2,486,272 (3,461,120) | 36,864 (0) | 11,493,376 (9,075,440) | 0 (0) | 11,530,240 |
| WARP 4 | 2,330,624 (4,026,368) | 49,152 (0) | 11,386,880 (8,272,624) | 0 (0) | 11,436,032 |
| WARP 5 | 2,514,944 (3,657,728) | 49,152 (0) | 12,341,248 (8,749,056) | 0 (0) | 12,390,400 |

- Shown: on hardware the judged figure is the first frame (`device` to `presented`) in every run; creating the chain and its
  target adds 0 B of private bytes (its buffers are video memory), and the 5 s of idle add 0 B. The spread between processes
  (7.06 to 8.25 MB) goes with the first frame's heap growth (1.69 to 2.61 MB of heap committed), though not in strict order
  (runs 2 and 5 swap).
- Shown: WARP's larger figure is also the first frame, 11.4 to 12.3 MB against 7.1 to 8.2 MB on hardware, 8.3 to 9.1 MB of
  it in the process heaps; creating WARP's chain and target adds only 37 to 70 KB, so its buffers are not allocated in process
  memory when the chain is created. One 1920 x 1080 x 4 B buffer is 8,294,400 B and two are 16,588,800 B; the data do not
  show which allocations the first frame makes, so that WARP renders the chain's buffers into process memory at the first
  frame is inferred, not shown.

## Releasing the device: measured, not built

Information beside the decision to keep the device; nothing in the library releases it at a hide.

- On the RTX 5080 the first release returns about 43 MB, 52.2 to 53.7 % of what creating the stack to its first frame cost.
- Creating it again costs 60,964,864 to 62,332,928 B, and the second release returns 81.5 to 84.0 % of that (table).
- Creating the stack again to a first frame takes 99 to 136 ms (second creation) and 99 to 116 ms (third); not judged.

Measured again on 2 December 2026, x64 Release, five fresh processes per adapter, by the bare child (no DxUi object, no window;
`DxUi.ControlTests.exe --heap-retention-bare <out> 5 5 --no-activate`; receipt `receipts/bare-device-x64-release.json`):
a Direct3D 11 device, a Direct2D device context, a DirectWrite factory and two 1920x1080 B8G8R8A8 textures with one draw, as
in section 3, then twice: every device object released (the Direct2D context's target cleared, the immediate context's
`ClearState` and `Flush`, every reference released, the device last; the shared DirectWrite factory is the process's) and,
2 s later, the same stack created again to its first draw. There is no swap chain: a windowless child has nothing to present
to, so the two textures stand for its buffers.

| Hardware run | Creation to first frame (idle minus guard) | First release returns | Share | Created again | Second release returns | Share of the second creation |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 81,281,024 | 43,290,624 | 53.3 % | 61,210,624 | 50,970,624 | 83.3 % |
| 2 | 81,174,528 | 43,524,096 | 53.6 % | 61,243,392 | 50,974,720 | 83.2 % |
| 3 | 81,063,936 | 43,520,000 | 53.7 % | 62,332,928 | 50,814,976 | 81.5 % |
| 4 | 81,498,112 | 42,549,248 | 52.2 % | 60,964,864 | 51,187,712 | 84.0 % |
| 5 | 82,157,568 | 43,241,472 | 52.6 % | 61,521,920 | 50,659,328 | 82.3 % |

- The working set the first release returns: 24,883,200 to 25,296,896 B.
- Wall time of `D3D11CreateDevice` (QueryPerformanceCounter, microseconds): first 122,473, 125,259, 125,003, 125,930,
  124,115; second 131,227, 95,892, 103,075, 94,828, 97,503; third 94,775, 103,952, 104,689, 111,920, 95,348. The whole
  stack to its first frame again (second / third): 136,012 / 98,881, 101,182 / 107,376, 107,360 / 108,700, 99,470 /
  115,795, 101,068 / 99,787.
- Modules: the release unloads the NVIDIA user-mode driver (`nvwgf2umx.dll`, `nvldumdx.dll`, `nvgpucomp64.dll`,
  `NvMemMapStoragex.dll`) and `WINMM.dll`; `nvppex.dll`, `nvspcap64.dll`, `dxcore.dll`, `directxdatabasehelper.dll` and system
  libraries the creation loaded stay loaded. The private bytes kept are therefore not the driver's image.
- WARP: creation to first frame 19,693,568 to 19,902,464 B; the first release returns 520,192 to 778,240 B (2.6 to 3.9 %);
  creating it again costs 528,384 to 786,432 B; `D3D10Warp.dll` unloads. `D3D11CreateDevice` takes 15,232 to 16,138 us the
  first time and 2,726 to 3,171 us the second.

## 4. The probe: method and validation

`DxUi::TestSupport::WalkProcessHeaps` lists the heaps of `GetProcessHeaps` (at most 64; more is reported as truncated) and
walks with `HeapWalk`, one heap at a time under `HeapLock`, into fixed storage owned by the caller (about 10 KB): nothing is
allocated between the lock and the unlock. What is and is not guaranteed:

- `HeapLock` excludes other threads only from a serialized heap. On a heap created with `HEAP_NO_SERIALIZE` it returns TRUE
  and excludes nobody (shown: such a heap of the test's own was walked under its "lock" by the first version of this probe,
  whose text said it was skipped), and no documented call tells how a heap was created. The probe therefore walks a heap only
  when its serialization is established: the process heap, and every heap whose low-fragmentation front end is on
  (`HeapCompatibilityInformation` 2; Windows does not enable it on a heap created with `HEAP_NO_SERIALIZE`). Every other heap
  is listed, never locked nor walked, counted in `skipped`, and its bytes are in no figure. The figures of this receipt, the
  clause 1 figure among them, are those of the walked heaps.
- Each heap's query, lock, walks and unlock run under a structured exception handler: a heap another thread destroys
  between the listing and the walk, or during it, is caught, counted in `faulted`, its figures dropped and its lock released
  if it was taken. A walk that lists more than 67,108,864 entries is stopped, counted in `bounded` and dropped. Not
  guaranteed: only access faults are caught; a heap the system's own heap code reports corrupt ends the process by its
  fail-fast report, which no handler catches; a heap destroyed while it is walked may be read without a fault. The handler's
  own path is run by `TestHeapWalkWalksOnlyHeapsWhoseLockExcludesOthers`: an access violation raised (a test-only fault)
  in the middle of the walk of a locked low-fragmentation heap of the test's own leaves that heap counted faulted with no
  figure, every other heap walked or skipped, the process alive, and the heap's lock free (another thread allocates in it).
  No fixture process destroys a heap while it samples; every memory sample of the receipts records `heaps`, `walked`,
  `skipped`, `faulted`, `bounded` and `failed` (5, 2, 3, 0, 0, 0 in every one). The walks every 20 steps (`heapTrace`)
  and before the sweep (`heapUnswept`) record figures only, not those counts.

Each walked heap is walked twice under its lock, first for its regions' address ranges. Per heap and in total:

- live bytes and blocks: busy entries at `cbData`, the size the caller asked for;
- low-fragmentation heap (LFH): its blocks are enumerated one by one, like back-end blocks, and its free slots in a
  subsegment in use are listed free entries. Validated: 4,000 blocks of 64 B move live bytes by exactly 256,000 and
  blocks by exactly 4,000 on an LFH heap;
- large blocks: a busy entry over 64 KB in no region of its heap is a VirtualAlloc'd block; it is live, and its
  `cbData + cbOverhead` is committed (its page rounding is not seen). A few small entries of a heap's own header lie before
  its first region's first block; they are on pages the region counts and are not large;
- committed bytes: the regions' `dwCommittedSize` plus the large blocks; reserved bytes add the regions'
  `dwUnCommittedSize`. Uncommitted ranges are address space and never counted free;
- free-but-committed bytes (the clause 1 figure): committed bytes minus live blocks and their headers. It holds the listed
  free blocks and their headers, region headers, and committed pages HeapWalk lists as no entry at all (an emptied LFH
  subsegment the heap keeps: freeing 2,000 blocks of 1,000 B left about 380 KB committed that no entry lists). The listed
  free figure alone (`freeListedBytes`) would miss those, so the clause uses the larger figure;
- live and listed free bytes by size class (class n holds blocks of (8 << n, 16 << n] B), which section 1 uses.

Validation, `TestHeapWalkProbeMeasuresKnownAllocations` (Embedded suite), exact on a heap of the test's own with its LFH
turned on (test code; DxUi sets no heap policy):

| Known case | Live bytes | Blocks | Committed | Free-but-committed after the free |
| --- | --- | --- | --- | --- |
| 4,000 x 64 B, allocated then freed | +256,000 then -256,000 | +4,000 then -4,000 | +389,120 then 0 | +320,000 (the freed bytes and headers) |
| 2,000 x 1,000 B | +2,000,000 then -2,000,000 | +2,000 then -2,000 | +2,056,192 then 0 | +2,016,000: the heap keeps them committed |
| 3 x 2 MiB (too large for a segment) | +6,291,456 then -6,291,456 | +3 then -3, large | +6,291,456 then -6,291,456 | 0 |

(Release and Debug read exactly these figures.) Through the C++ allocator on the process heap, with other threads
alive and so not exact, 2,000 x 1,000 B move live bytes by 2,007,624 B in Release (this tree) and 2,111,156 B in Debug, whose CRT adds its
own header inside each heap block. Under AddressSanitizer the C++ allocator and `HeapAlloc` are served by ASan's own
allocator and the probe does not see them (section 5): no gate figure is taken under ASan.

In the fixture receipts the probe runs in every memory sample (`heap`), after the run's resource tracker was swept (a phase
sample follows the sweep of the phase's last step), and again before that sweep (`heapUnswept`), because the tracker keeps
every layout created since its last sweep alive (W9.4). In the `FX9` hardware receipt the two differ by at most 161,821 B
of live bytes at a phase end. Like private bytes and working set, the heap figures are advisory: the determinism gate never
compares them and no counted field depends on them.

## The W9.1 hide figure, re-measured

W9.1 recorded that hiding a `Grid` returns about 3 KB of the 250 KB its cells added. That probe did not sweep the tracker.
The swept probe (`--grid-hide-release Hardware Layouts|Runs FX5|FX9`, hardware, x64 Release, five fresh processes each, the
five equal in every row):

| Scene, cells | First hide returns | Second show adds |
| --- | ---: | ---: |
| `FX5` (W9.1's scene), 12 layout cells as in W9.1 | 217,472 B | 217,248 B |
| `FX5`, glyph-run cells (W9.4, the code today) | 7,536 B | 6,080 B |
| `FX9`, 84 layout cells | 1,632,436 B | 1,612,510 B |
| `FX9`, glyph-run cells | 157,600 B | 125,146 B |

Measured again on this tree (`grid-hide-` lines of `receipts/runs-x64-release.txt`); on the first W9.5 tree the `FX9` rows read
3,120,437 B and 1,645,601 B for the first hide, the second show the same as here. So hiding returns what the cells cost;
the 3 KB was the tracker holding the released layouts.

## 5. Debug and ASan Debug

Not the figures of record; measured on the first W9.5 tree, before the correction and with the first probe, and not
measured again on this tree.

- Debug, x64, hardware, three fresh processes per fixture: clause 1 `FX9` 12,160,208, 10,591,712 and 13,125,840 B (NOT
  MET), `FX3` 589,616, 315,440 and 596,464 B (met).
- Debug, the WindowHost gate tests (five fresh processes per adapter): clause 3 hardware 68,923,392 to 70,537,216 B and
  WARP 13,352,960 to 15,597,568 B (NOT MET); clause 2 hardware 67,969,024 to 69,459,968 B (NOT MET), WARP 6,922,240 to
  8,347,648 B; hardware hidden minus the `device` step 8,695,808 to 10,555,392 B; second hide minus first hide 507,904 to
  651,264 B on hardware, 86,016 to 1,781,760 B on WARP. Process entry is about 21 MB in Debug against 3 MB in Release (the
  Debug runtime and the test executable's Debug image).
- The probe's validation reads the same exact figures in Debug and Release (the table of section 4); through the C++
  allocator 2,111,156 B in Debug and 2,007,104 B in Release.
- ASan Debug: AddressSanitizer serves `HeapAlloc` on every heap, and the C++ allocator, from its own allocator, so known
  allocations never reach a heap the walk lists: 2,000 blocks of 1,000 B move the walked live bytes by 0 B over 6 heaps,
  and the `FX9` and `FX3` runs read 1,072 B and 0 B of growth on heaps of about 0.25 MB free. The probe walks every heap
  without error there, which is what the ASan validation asserts; no ASan figure is a heap figure of the system heap, and
  none is judged.
- In-process figures (the suite tests, after other tests): the Embedded suite's own `FX9` and `FX3` runs start from about
  115 to 123 MB free-but-committed left by earlier tests and read 0.2 to 1.7 MB (`FX9`) and below 0 (`FX3`) on WARP in
  Release and Debug. That is why clause 1 is judged in fresh processes.

## Options for the clauses that are not met

Measured or estimated effects, for the developer to choose from. None is a decision, and no product code was changed.

- Clause 1, `FX9`:
  - A. Make a region paint end a generation for the strings inside its region (release the entries the region covered but
    did not draw). Estimated: the table then holds what is on screen, as with the 64-entry or disabled table measured above
    (clause 1 met), while keeping the hits of strings that stay on screen. Built as the W9.5 correction; measured in
    section 1a (clause 1 met on hardware).
  - B. Lower `kTextLayoutCacheMaxEntries`. Measured: 256 entries 2.1-2.2 MB (not met), 64 entries met. Cost: during the
    `Tree` scroll 29,608 `DrawText` re-layouts at 64 entries against 13,068, and `FX12`'s 1,014 distinct strings would
    no longer fit (the bound's own reason, `src/Controls/DxUi.Internal.h`).
  - C. Keep the code and restate the clause for scenes that scroll by region paints, with this figure.
  - An application's own heap policy also changes the figure; DxUi leaves that policy to the application.
- Clauses 2 and 3 (hardware): the Direct3D 11 device alone costs about 54-56 MB private on this driver (bare experiment).
  Decided by the developer on 29 November 2026: the device is kept while a window is hidden and both clauses are restated
  (D and F in substance; section 3a); E is not built (its release figures: "Releasing the device: measured, not built").
  - D. Restate the idle line in DxUi-owned bytes or above the device, as W9.1's record already asks the developer:
    measured above the `device` step, idle is about 7.8 MB on hardware and the hide ends 7.1-7.5 MB above it.
  - E. Destroy the native device stack at a hide when no other host of the thread holds it. Estimated from the bare
    experiment: about 54 MB returned on hardware, at about 105 ms per show to create it again (W2.4's figure). It is the
    alternative the developer declined for minimize on 29 November 2026 ("Keep the device"); whether that covers a hide is
    the developer's to say. Not measured here.
  - F. Judge clause 2 against the state after the first show (the second-cycle figure): within 1 MB in every hardware run
    (at most 929,792 B). That changes the clause's words, which is the developer's call.

## Files

- [receipts](receipts/README.md): the JSON and the per-run lines.
- Commands: `Tests/README.md`, "Performance fixtures".
