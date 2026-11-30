# W9.5 receipts

The raw evidence behind [the W9.5 receipt](../README.md), x64 Release, RTX 5080 and WARP. Each JSON carries input hashes
(`benchmarkInputs`, SHA-256 of each file as the Windows checkout holds it), added after the run; `benchmarkInputsSource`
says what they are.

- The receipts of 29 November 2026 (those without "restated", "release", "corrected" or "region-keep" in their names) carry
  the hashes of the sources of the first version of the W9.5 measurement commit, before it was rebased onto the commit that
  keeps the test runner's entry frame small: since then `Tests/Controls/DxUi.Tests.Runner.cpp` and
  `Tests/Controls/Controls.Tests.HeapRetention.cpp` changed (the dispatch out of `wmain`, the restated clauses), so those
  hashes are not this tree's. Their binary was also built before the last edit of
  `Tests/Embedded/Embedded.Tests.PerformanceHeapRetention.h` and before a comment of `Tests/Support/Support.Tests.HeapWalk.h`
  was corrected; that edit changed only the AddressSanitizer branch of the probe's validation test (compiled out of a Release
  build). The probe, the runners and the measuring commands of those runs are the ones in that version.
- `fx13-window-heap-retention-restated-x64-release.json` and `bare-device-release-x64-release.json` (30 November 2026) carry
  the hashes of the sources their binary was built from. Those equal the measurement commit's in every hashed file but two:
  `Tests/Controls/Controls.Tests.HeapRetention.cpp` (formatting only) and `src/Controls/DxUi.Internal.h` (the test-only
  accessor was not yet inside `#if DXUI_ENABLE_DIAGNOSTICS`, which is always 1).
- The receipts of the correction (`fx9-default-embedded-hardware-x64-release-corrected-run1.json`,
  `fx9-default-embedded-hardware-x64-release-region-keep.json`) carry the hashes of the correction commit's sources, from which
  their binary was built: every hashed file is the same.

- `fx9-default-embedded-hardware-x64-release-run1.json`, `fx3-default-embedded-hardware-x64-release-run1.json`: the first
  of five clause 1 runs of each fixture, a fresh process each, written by
  `DxUi.EmbeddedTests.exe --heap-retention-receipt Hardware <dir> FX9|FX3`. Every memory sample carries `heap` and
  `heapUnswept`; `memory.heapTrace` is the walk every 20 steps; `memory.heapRetention` is the clause 1 figure.
- `fx9-default-embedded-hardware-x64-release-table-limit-64-run1.json`: the same run with the host layout table's test
  seam at 64 entries (`TableLimit=64`), the experiment of section 1 of the receipt.
- `fx13-window-heap-retention-x64-release.json`: clauses 2 and 3, five fresh processes on each adapter, every step,
  written by `DxUi.ControlTests.exe --heap-retention <out> 5 5 --no-activate`.
- `bare-device-x64-release.json`: the attribution experiment without DxUi, five fresh processes on each adapter,
  `DxUi.ControlTests.exe --heap-retention-bare <out> 5 5 --no-activate`.
- `fx13-window-heap-retention-restated-x64-release.json`: the restated clauses 2 and 3 (receipt section 3a), five fresh
  processes per adapter with the `stack` sample point, written by the same command on 30 November 2026.
- `bare-device-release-x64-release.json`: the bare experiment with two release-and-create-again cycles, their wall times and
  the modules the first creation loaded (receipt, "Releasing the device: measured, not built"), written by
  `--heap-retention-bare` on 30 November 2026.
- After the correction of the host text layout table (receipt section 1a), x64 Release, 30 November 2026:
  `runs-x64-release-corrected.txt` (the clause 1 line of every run, five per fixture and adapter),
  `fx9-default-embedded-hardware-x64-release-corrected-run1.json` (the first `FX9` hardware run),
  `fx9-default-embedded-hardware-x64-release-region-keep.json` (the same binary with the correction off, `RegionKeep`), and
  `text-work-corrected-x64-release.txt` (per phase of `FX9`, `FX3`, `FX5`, `FX1`, `FX11` and `FX12` on the embedded host
  and of `FX1`, `FX11` and `FX12` on the window host: `DrawText` re-layouts, layouts created, misses, hits, overflows,
  region releases and re-misses, corrected / before).
- `runs-x64-release.txt`: the printed clause 1 line of every run (FX9 and FX3, five each on each adapter, and the three
  table experiments, three runs each) and every `--grid-hide-release` line.
