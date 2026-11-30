# W9.5 heap retention: receipt

Plan item `W9.5` of the [performance and motion plan](../../../Specs/Plans/WIP/PerformanceAndMotion_2026-11-13.md).
Contract: [performance and resources, "Heap retention"](../../../Specs/Core/Core_PerformanceAndResources.md#heap-retention).

- Hardware adapter: NVIDIA GeForce RTX 5080, driver 32.0.16.1714. WARP: "Microsoft Basic Render Driver".
- Build: x64 Release, the figures of record (MSVC 19.52.37025, Windows build 26300), source of the W9.5 commit on base
  `d94776350`. Debug and ASan Debug are in section 5. The machine was shared with other builds: wall times are
  not judged; memory figures are.
- This item changes no product code. DxUi sets no heap policy (no `HeapSetInformation`, `HeapCompact` or private heap in
  `src`): the process heap's policy is the application's.
- The probe: `Tests/Support/Support.Tests.HeapWalk.h` (method and validation in section 4). Raw evidence:
  [receipts](receipts/README.md).

## Gate

The developer's decision of 29 November 2026 on this measurement: the device is kept while a window is hidden, as it is while
one is minimized (`W9.2`), and clauses 2 and 3 are restated (plan item `W9.5`, "Restated"; the `G13` row). Clause 1 is
unchanged.

| Clause | Figure (x64 Release, five fresh processes) | Bound | Verdict |
| --- | --- | --- | --- |
| 1. `FX9` 10 s: free-but-committed growth after warm-up, after the correction (section 1a) | hardware -118,000 to -117,984 B | 2,000,000 B | met in 5 of 5 |
| 1. `FX3`: the same, after the correction | hardware 164,784 to 1,528,944 B | 2,000,000 B | met in 5 of 5 |
| 1. `FX9`, before the correction | hardware 11,972,304 to 17,405,216 B | 2,000,000 B | **NOT MET** |
| 1. `FX3`, before the correction | hardware 138,448 to 423,568 B | 2,000,000 B | met |
| 2, restated. hardware `FX13`: after the second hide, private bytes within 1 MB of after the first hide | 626,688 to 643,072 B | 1,000,000 B | met in 5 of 5 |
| 3, restated. idle native window, private above its device stack at 1080p (`G13`) | hardware 7,213,056 to 8,781,824 B | 8,000,000 B | **met in 3 of 5** |
| the device stack's own cost (recorded, not bounded) | hardware 57,561,088 to 58,204,160 B; WARP 2,068,480 to 2,379,776 B | none | recorded |
| 2, original. hardware `FX13`: after hide, private bytes within 1 MB of pre-show | 64,606,208 to 66,093,056 B above pre-show | 1,000,000 B | **NOT MET** |
| 3, original. idle native window, private above process entry at 1080p (`G13`) | hardware 65,564,672 to 67,043,328 B | 8,000,000 B | **NOT MET** |

WARP, labelled, beside the hardware figures: clause 1 after the correction `FX9` 8,150,672 to 11,459,008 B and `FX3`
4,905,760 to 5,928,368 B (both NOT MET: WARP's own heap use, section 1a); before it `FX9` 37,666,384 to 45,578,416 B and
`FX3` 4,572,768 to 5,773,792 B (both NOT MET); restated clause 2 -315,392 to 1,343,488 B (met in 4 of 5), restated clause 3 10,653,696 to
11,571,200 B (met in 0 of 5); original clauses: after hide 6,889,472 to 7,720,960 B above pre-show, idle 12,849,152 to
14,106,624 B above entry (NOT MET). Every value follows; the restated clauses in [section 3a](#3a-the-restated-clauses-2-and-3).

The gate tests report these figures and do not fail on a NOT MET verdict, as W9.2's video memory gates do; they assert
the method (a warm-up baseline and later points, every heap walked, each child on the adapter it asked for).

## 1. Clause 1: free-but-committed growth after warm-up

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
  out again; their CPU time is not measured here (shared machine).
- WARP adds its own: on WARP the same scroll ends with heap live 94.3 to 101.3 MB (hardware 57.7 MB), and `FX3`, which
  grows at most 0.42 MB on hardware, grows 4.6 to 5.8 MB on WARP from its first wheel phase, in 1-8 KB blocks. Binary and
  scene are the same, so the difference is WARP's rendering memory in the process heap.

## 1a. Clause 1 after the correction of the host text layout table

The cause found above is corrected (the W9.5 correction, [retained text layouts](../../../Specs/Core/Core_PerformanceAndResources.md#retained-text-layouts)):
a region paint still starts no generation of the host's text layout table, and now ends one for the strings inside its
region. Every entry records where its string's ink is on screen (device pixels of the view, joined when the same entry is
drawn at more than one place). At the end of a region paint that painted all its rectangles, an entry it did not draw whose
place is gone (enclosed by one rectangle, or met by one for an entry drawn at one place only) counts an absence, and is
released at its second absence in a row: a region paint that does not paint over its place neither counts nor resets it, and
a draw resets it. The table's ceiling, its key and what a whole paint does are unchanged. The figures before the correction
above are kept as they were measured.

Measured on 30 November 2026, x64 Release, the same probe, command and method as section 1 (one fixture per fresh process,
five per fixture and adapter); every line in `receipts/runs-x64-release-corrected.txt`:

| Fixture, adapter | Run 1 | Run 2 | Run 3 | Run 4 | Run 5 | Verdict | Before the correction |
| --- | ---: | ---: | ---: | ---: | ---: | --- | --- |
| `FX9`, hardware | -117,984 | -117,984 | -117,984 | -118,000 | -118,000 | met in 5 of 5 | 11,972,304 to 17,405,216, NOT MET |
| `FX3`, hardware | 334,224 | 410,720 | 164,784 | 1,528,944 | 345,056 | met in 5 of 5 | 138,448 to 423,568, met |
| `FX9`, WARP | 8,953,120 | 8,150,672 | 8,244,816 | 11,459,008 | 9,552,592 | NOT MET | 37,666,384 to 45,578,416, NOT MET |
| `FX3`, WARP | 5,801,072 | 5,184,096 | 5,928,368 | 4,905,760 | 5,383,120 | NOT MET | 4,572,768 to 5,773,792, NOT MET |

- Hardware `FX9`: the peak is now at the end of `hover`, before any scroll; the 10 s `Tree` scroll adds none. During it the
  table releases 3,594 layouts at the region paints that scrolled their strings out.
- WARP `FX9`, shown: the fixture runner's `trackedLiveBytes` (live C++ bytes through the test executable's counting
  `operator new` since the scene build: every C++ allocation of DxUi and of the test, not a system component's `HeapAlloc`)
  is 90,850 B after the `Grid` scroll and 92,322 B after the `Tree` scroll on both adapters alike, and the table's counters
  of the `Tree` phase are the same on both; over that phase the heap's live bytes stay flat on hardware (21,321,838 to
  21,326,922 B, run 1 of the first set) and grow by 52.5 MB on WARP (16.8 to 69.4 MB). The growth is therefore not DxUi's
  allocations and happens only on the software adapter; that it is WARP's rasterizer rather than another component of the
  WARP path is inferred. `FX3` on WARP, where the table does nothing, shows the same kind of growth (section 1).
- `FX3` does not scroll text by region paints: its table counters are equal with and without the correction (below). Its
  hardware run 4 (1,528,944 B) is the highest of the ten hardware `FX3` runs measured; its text work is the same as the others'.

### Re-layouts against the table as shipped

The same binary with the correction switched off by a test seam (`--heap-retention-receipt Hardware <dir> FX<N> RegionKeep`
on the embedded host, `--fixture-receipt FX<N> <out> RegionKeep` on the window host, WARP), one run each; the counters are
deterministic. Per phase, corrected / before: `DrawText` re-layouts (`resources.implicitTextLayout.created`) and text layouts
created (`resources.textLayout.created`). Every phase not listed is equal in both (all phases of `FX3`, `FX5` and `FX1` on
both hosts and of `FX12`, `value` included; `FX11` except its `Tree` phases). The whole comparison is in
`receipts/text-work-corrected-x64-release.txt`.

| Fixture, host | Phase | `DrawText` re-layouts | Layouts created | Region releases | Re-misses at the same place |
| --- | --- | ---: | ---: | ---: | ---: |
| `FX9`, embedded | `tree` (10 s scroll) | 0 / 13,068 | 4,800 / 3,220 | 3,594 | 0 |
| `FX9`, embedded | `tree-keys` | 0 / 0 | 80 / 105 | 80 | 0 |
| `FX11`, embedded | `tree-expand-30hz` / `tree-collapse-30hz` | 0 / 0 | 18 / 16, 20 / 17 | 14, 13 | 0, 0 |
| `FX11`, embedded | `tree-expand-60hz` / `tree-collapse-60hz` | 0 / 0 | 32 / 24, 32 / 20 | 26, 23 | 0, 0 |
| `FX11`, embedded | `tree-expand-144hz` / `tree-collapse-144hz` | 0 / 0 | 57 / 30, 65 / 29 | 52, 58 | 1, 5 |
| `FX11`, embedded | `tree-expand-240hz` / `tree-collapse-240hz` | 0 / 0 | 101 / 38, 97 / 28 | 94, 88 | 1, 5 |
| `FX11`, window | `tree-expand-30hz` / `tree-collapse-30hz` | 0 / 0 | 16 / 16, 15 / 6 | 16, 9 | 0, 0 |
| `FX11`, window | `tree-expand-60hz` / `tree-collapse-60hz` | 0 / 0 | 29 / 22, 28 / 9 | 27, 22 | 0, 0 |
| `FX11`, window | `tree-expand-144hz` / `tree-collapse-144hz` | 0 / 0 | 61 / 30, 63 / 12 | 60, 58 | 1, 3 |
| `FX11`, window | `tree-expand-240hz` / `tree-collapse-240hz` | 0 / 0 | 104 / 35, 89 / 10 | 101, 84 | 1, 4 |

What the rises are:
- `FX9` `tree`: strings scrolled out are released and laid out again when the scroll brings them back; none returned to
  the place it was released from (0 re-misses), so none was released while on screen. The shipped table kept them until it
  was full and then drew 13,068 strings through `DrawText`, each a layout of its own: the scroll's layout work is 4,800
  against 16,288.
- `FX11`'s `Tree` expand and collapse animations. Shown, with a local trace of every miss (not committed): of `FX11`'s 479
  misses only 131 have a row box exactly 28 DIP high; the others are the same strings, in the same format, at neighbouring
  floats, because a sliding row's box height is computed from fractional positions. Three keys of one string, width 184
  (`0x43380000`): `Item 1.2` at height 27.9999962 (`0x41dffffe`), 28 (`0x41e00000`) and 28.0000038 (`0x41e00001`); `Item
  1.4` occurs at five heights from 27.9999924 to 28.0000076. The table keys a layout by its exact box size, so each variant
  is a key of its own; the shipped table kept every variant, and releasing what leaves the screen lays them out again. It is
  not fixed by this item (a follow-up of its own).
- With a release at the first absence (measured first, same method; its comparison is not kept as a receipt) `FX12`
  `value` rose to 4 / 2 layouts created; two absences in a row removed that rise (2 / 2) and halved `FX11`'s.

`FX11`'s `Tree` phases, layouts created, three ways: before the correction, released at the first absence, released at the
second (the correction as built). The rise that remains is the float-key cause above, which this item does not fix.

| Host | Phase | 30 Hz | 60 Hz | 144 Hz | 240 Hz |
| --- | --- | --- | --- | --- | --- |
| embedded | `tree-expand`: before / first absence / second | 16 / 26 / 18 | 24 / 47 / 32 | 30 / 100 / 57 | 38 / 172 / 101 |
| embedded | `tree-collapse`: before / first absence / second | 17 / 23 / 20 | 20 / 44 / 32 | 29 / 103 / 65 | 28 / 142 / 97 |
| window | `tree-expand`: before / first absence / second | 16 / 28 / 16 | 22 / 40 / 29 | 30 / 103 / 61 | 35 / 185 / 104 |
| window | `tree-collapse`: before / first absence / second | 6 / 21 / 15 | 9 / 38 / 28 | 12 / 99 / 63 | 10 / 136 / 89 |

Cost, not judged in time (shared machine): each entry holds 24 B for its place and the paint that last drew it, and 1 B for
its absences (in the padding: 88 to 112 B by count in Release); each draw through the table reads the target's transform
once; a completed region frame walks the table once.

## 2. Clause 2 as first worded: after hide, private bytes within 1 MB of pre-show

The original clause, measured before the restatement (the restated clause is in section 3a).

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

The original clause, measured before the restatement (the restated clause is in section 3a).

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

Measured on 30 November 2026, x64 Release, five fresh processes per adapter, by the same child as sections 2 and 3 with one
more sample point (`DxUi.ControlTests.exe --heap-retention <out> 5 5 --no-activate`; receipt
`receipts/fx13-window-heap-retention-restated-x64-release.json`). The sample points, the same in every run:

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
| hardware, restated clause 3: idle minus `stack` (bound 8,000,000 B) | 7,299,072 | 7,598,080 | 8,781,824 | 8,286,208 | 7,213,056 | met, met, NOT MET, NOT MET, met: **met in 3 of 5** |
| hardware, restated clause 2: `rehidden` minus `hidden` (bound 1,000,000 B) | 643,072 | 626,688 | 643,072 | 643,072 | 643,072 | met in 5 of 5 |
| hardware, the device stack's own cost: `stack` minus `built` | 57,786,368 | 57,561,088 | 57,827,328 | 58,073,088 | 58,204,160 | recorded |
| WARP, restated clause 3 | 11,571,200 | 10,653,696 | 11,530,240 | 10,715,136 | 11,476,992 | met in 0 of 5 |
| WARP, restated clause 2 | 0 | 552,960 | -315,392 | 757,760 | 1,343,488 | met in 4 of 5 |
| WARP, the device stack's own cost | 2,252,800 | 2,068,480 | 2,379,776 | 2,072,576 | 2,084,864 | recorded |
| hardware, original clause 3: idle minus `entry` | 65,359,872 | 65,425,408 | 66,871,296 | 66,629,632 | 65,695,744 | NOT MET (0 of 5) |
| hardware, original clause 2: `hidden` minus `built` | 64,405,504 | 64,610,304 | 65,929,216 | 65,679,360 | 64,737,280 | NOT MET (0 of 5) |

The original clauses in these runs agree with sections 2 and 3.

### The idle line by step

Private bytes added by each step between the sample points (in brackets the process heaps' committed bytes); the judged figure
is the sum of the last three.

| Run | `built` to `stack` | `stack` to `device` | `device` to `presented` | `presented` to idle 5 s | judged |
| --- | ---: | ---: | ---: | ---: | ---: |
| hardware 1 | 57,786,368 (10,129,408) | 0 (0) | 7,299,072 (1,708,032) | 0 (0) | 7,299,072 |
| hardware 2 | 57,561,088 (9,760,768) | 0 (0) | 7,598,080 (2,023,424) | 0 (0) | 7,598,080 |
| hardware 3 | 57,827,328 (9,383,936) | 0 (0) | 8,781,824 (2,953,216) | 0 (0) | 8,781,824 |
| hardware 4 | 58,073,088 (9,826,304) | 0 (0) | 8,286,208 (2,338,816) | 0 (0) | 8,286,208 |
| hardware 5 | 58,204,160 (9,932,800) | 0 (0) | 7,213,056 (1,822,720) | 0 (0) | 7,213,056 |
| WARP 1 | 2,252,800 (3,690,496) | 49,152 (0) | 11,481,088 (7,753,728) | 40,960 (0) | 11,571,200 |
| WARP 2 | 2,068,480 (3,538,944) | 69,632 (0) | 10,567,680 (6,778,880) | 16,384 (0) | 10,653,696 |
| WARP 3 | 2,379,776 (3,325,952) | 53,248 (0) | 11,468,800 (9,022,192) | 8,192 (0) | 11,530,240 |
| WARP 4 | 2,072,576 (3,485,696) | 98,304 (0) | 10,612,736 (6,893,568) | 4,096 (0) | 10,715,136 |
| WARP 5 | 2,084,864 (3,366,912) | 61,440 (0) | 11,415,552 (7,835,648) | 0 (0) | 11,476,992 |

- Shown: on hardware the whole judged figure, and so its whole 1.57 MB spread between processes (7,213,056 to 8,781,824 B),
  is the first frame (`device` to `presented`); creating the chain and its target adds 0 B of private bytes (its buffers are
  video memory: local video 8,843,264 B at `device`, 18,309,120 B at `presented`) and the 5 s of idle add 0 B. The spread
  follows the heap: the runs ordered by the first frame's private bytes are ordered by its heap growth (1.71 to 2.95 MB).
- Shown: WARP's larger figure is also the first frame, 10.6 to 11.5 MB against 7.2 to 8.8 MB on hardware, 6.8 to 9.0 MB of
  it in the process heaps; creating WARP's chain and target adds only 49 to 98 KB, so its buffers are not allocated in process
  memory when the chain is created. One 1920 x 1080 x 4 B buffer is 8,294,400 B and two are 16,588,800 B; the data do not
  show which allocations the first frame makes, so that WARP renders the chain's buffers into process memory at the first
  frame is inferred, not shown.

## Releasing the device: measured, not built

Information beside the decision to keep the device; nothing in the library releases it at a hide.

- On the RTX 5080 the first release returns about 43 MB, 52.7 to 53.7 % of what creating the stack to its first frame cost.
- What is not returned grows from one cycle to the next: private bytes after the first release and after the second, five
  runs: 41,488,384 then 52,625,408; 40,591,360 then 52,011,008; 40,607,744 then 50,507,776; 41,426,944 then 50,913,280;
  41,775,104 then 52,154,368 B.
- Creating the stack again to a first frame takes 101 to 164 ms (second creation) and 113 to 155 ms (third), on a shared
  machine; not judged.

Measured on 30 November 2026, x64 Release, five fresh processes per adapter, by the bare child (no DxUi object, no window;
`DxUi.ControlTests.exe --heap-retention-bare <out> 5 5 --no-activate`; receipt `receipts/bare-device-release-x64-release.json`):
a Direct3D 11 device, a Direct2D device context, a DirectWrite factory and two 1920x1080 B8G8R8A8 textures with one draw, as
in section 3, then twice: every device object released (the Direct2D context's target cleared, the immediate context's
`ClearState` and `Flush`, every reference released, the device last; the shared DirectWrite factory is the process's) and,
2 s later, the same stack created again to its first draw. There is no swap chain: a windowless child has nothing to present
to, so the two textures stand for its buffers.

| Hardware run | Creation to first frame (idle minus guard) | First release returns | Share | Created again | Second release returns | Share of the second creation |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 81,575,936 | 43,188,224 | 52.9 % | 61,898,752 | 50,761,728 | 82.0 % |
| 2 | 81,022,976 | 43,511,808 | 53.7 % | 63,012,864 | 51,593,216 | 81.9 % |
| 3 | 80,855,040 | 43,335,680 | 53.6 % | 51,982,336 | 42,082,304 | 81.0 % |
| 4 | 81,248,256 | 42,917,888 | 52.8 % | 60,477,440 | 50,991,104 | 84.3 % |
| 5 | 81,833,984 | 43,163,648 | 52.7 % | 60,895,232 | 50,515,968 | 83.0 % |

- The working set the first release returns: 24,137,728 to 24,748,032 B.
- Wall time of `D3D11CreateDevice` (QueryPerformanceCounter, microseconds): first 184,364, 187,336, 139,727, 137,398,
  132,781; second 153,690, 96,586, 113,604, 158,212, 111,491; third 148,608, 110,668, 108,699, 108,944, 110,171. The whole
  stack to its first frame again (second / third): 161,262 / 154,567, 100,975 / 115,497, 119,364 / 113,018, 163,808 /
  113,682, 115,493 / 115,419.
- Modules: the release unloads the NVIDIA user-mode driver (`nvwgf2umx.dll`, `nvldumdx.dll`, `nvgpucomp64.dll`,
  `NvMemMapStoragex.dll`) and `WINMM.dll`; `nvppex.dll`, `nvspcap64.dll`, `dxcore.dll`, `directxdatabasehelper.dll` and system
  libraries the creation loaded stay loaded. The private bytes kept are therefore not the driver's image.
- WARP: creation to first frame 19,660,800 to 20,070,400 B; the first release returns 516,096 to 659,456 B (2.6 to 3.3 %);
  creating it again costs 540,672 to 667,648 B; `D3D10Warp.dll` unloads. `D3D11CreateDevice` takes 13,152 to 17,814 us the
  first time and 2,207 to 2,985 us the second.

## 4. The probe: method and validation

`DxUi::TestSupport::WalkProcessHeaps` walks every heap of `GetProcessHeaps` (at most 64; more is reported as truncated) with
`HeapWalk`, one heap at a time under `HeapLock`, into fixed storage owned by the caller (about 10 KB): nothing is allocated
between the lock and the unlock. A heap that cannot be locked is skipped and counted, never walked unlocked. Each heap is
walked twice under its lock, first for its regions' address ranges. Per heap and in total:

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
alive and so not exact, 2,000 x 1,000 B move live bytes by 2,007,104 B in Release and 2,111,156 B in Debug, whose CRT adds its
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
| `FX9`, 84 layout cells | 3,120,437 B | 1,612,510 B |
| `FX9`, glyph-run cells | 1,645,601 B | 125,146 B |

(An earlier set of the same binary's product code had one `FX5` layout run of five at 227,748 B and 320,837 B.) So hiding
returns what the cells cost; the 3 KB was the tracker holding the released layouts. The `FX9` rows equal W9.4's.

## 5. Debug and ASan Debug

Not the figures of record; the same verdicts.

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
