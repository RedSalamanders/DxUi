# W9.5 receipts

The raw evidence behind [the W9.5 receipt](../README.md), x64 Release, RTX 5080 and WARP, measured again on 2 December 2026
from binaries built from the committed sources of `1397478c7` (the tree that closes step 2, with the W9.5 corrections of
1 December 2026); no source changed during the build and the runs. Each JSON carries input hashes (`benchmarkInputs`):
the SHA-256 of 22 files (the fixture framework, the heap probe, the two receipt commands and their runners, and the
library files the text layout table and the work counters live in; the list is the JSON's `benchmarkInputs` keys) as
`git cat-file --filters 1397478c7:<path>` gives them, computed after the run by a script that is not in the tree;
`benchmarkInputsSource` says so. `validate.ps1` checks only their form (a JSON object of 64-digit hexadecimal hashes); no
committed tool compares them with a commit. Every hashed file is the same in `1397478c7` and in the commit that added these
receipts. The one exception: `fx13-window-heap-retention-x64-release.json`, the only receipt here that prints the idle bound,
was measured again the same day from binaries built from `533c4142d` (the restatement of that bound to 10 MB), and its hashes
are those of `533c4142d`, named in its `benchmarkInputsSource`; the other receipts are of `1397478c7`.

- `fx9-default-embedded-hardware-x64-release-run1.json`, `fx3-default-embedded-hardware-x64-release-run1.json`: the first
  of five clause 1 runs of each fixture, a fresh process each, written by
  `DxUi.EmbeddedTests.exe --heap-retention-receipt Hardware <dir> FX9|FX3`. Every memory sample carries `heap` (with the heaps
  listed, walked, skipped, faulted, bounded and failed) and `heapUnswept`; `memory.heapTrace` is the walk every 20 steps;
  `memory.heapRetention` is the clause 1 figure.
- `fx9-default-embedded-hardware-x64-release-region-keep.json`: the same binary with the region release off (`RegionKeep`),
  the sensitivity run of section 1a.
- `fx9-default-embedded-hardware-x64-release-table-limit-64-run1.json`: the same run with the host layout table's test
  seam at 64 entries (`TableLimit=64`), the experiment of section 1.
- `fx13-window-heap-retention-x64-release.json`: clauses 2 and 3, restated and original, five fresh processes on each
  adapter, every sample point, written by `DxUi.ControlTests.exe --heap-retention <out> 5 5 --no-activate`; `boundsBytes`
  states each bound in bytes (the idle line: 10,000,000 B, judged on the hardware adapter, by the developer's decision of 2 December 2026; 9,000,000 B
  from 30 November until then).
- `bare-device-x64-release.json`: the attribution experiment without DxUi, five fresh processes on each adapter, with two
  release-and-create-again cycles, their wall times and the modules the first creation loaded,
  `DxUi.ControlTests.exe --heap-retention-bare <out> 5 5 --no-activate`.
- `runs-x64-release.txt`: the printed clause 1 line of every run (`FX9` and `FX3`, five each on each adapter, the
  `RegionKeep` run on each adapter, and the three table experiments, three runs each on each adapter) and every
  `--grid-hide-release` line (five runs of each scene on each adapter).
- `text-work-x64-release.txt`: per phase of `FX9`, `FX3`, `FX5`, `FX1`, `FX11` and `FX12` on the embedded host (hardware) and
  of `FX1`, `FX11` and `FX12` on the window host (WARP): `DrawText` re-layouts, layouts created, misses, hits, overflows,
  region releases and re-misses, and the three counters of what became of the place of a draw with no ink on screen
  (kept, placed by the drawing control, placed nowhere), corrected / the same binary with the correction off.
