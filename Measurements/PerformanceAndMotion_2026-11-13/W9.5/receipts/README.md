# W9.5 receipts

The raw evidence behind [the W9.5 receipt](../README.md), x64 Release, RTX 5080 and WARP, measured on 30 November 2026 from
binaries built from the committed sources of the W9.5 corrections on the integration tip `c7efbb30b`; no source changed
during the builds and runs. Each JSON carries input hashes (`benchmarkInputs`, SHA-256 of each file as the Windows checkout
writes it), added after the run; `benchmarkInputsSource` says what they are. Every hashed file is the same in the commit that
adds these receipts.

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
  states each bound in bytes (the idle line: 8,000,000 B).
- `bare-device-x64-release.json`: the attribution experiment without DxUi, five fresh processes on each adapter, with two
  release-and-create-again cycles, their wall times and the modules the first creation loaded,
  `DxUi.ControlTests.exe --heap-retention-bare <out> 5 5 --no-activate`.
- `runs-x64-release.txt`: the printed clause 1 line of every run (`FX9` and `FX3`, five each on each adapter, the
  `RegionKeep` run on each adapter, and the three table experiments, three runs each) and every `--grid-hide-release` line.
- `text-work-x64-release.txt`: per phase of `FX9`, `FX3`, `FX5`, `FX1`, `FX11` and `FX12` on the embedded host (hardware) and
  of `FX1`, `FX11` and `FX12` on the window host (WARP): `DrawText` re-layouts, layouts created, misses, hits, overflows,
  region releases and re-misses, corrected / the same binary with the correction off.
