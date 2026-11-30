# W7.1 receipts

The raw evidence behind [the W7.1 receipt](../README.md), x64, WARP, embedded host, hidden. Each JSON carries the input hashes
of the sources of the test program that wrote it (`benchmarkInputs`, SHA-256 of each file as the Windows checkout holds it),
added after the run; `benchmarkInputsSource` says whose files they are. The hashes are of the test program's own sources
(the fixture, the gate tests, the parser, semantic and editor sources and the counter list), taken from the tree each binary
was built from.

- `fx8-default-after-x64-release.json`, `fx8-full-after-x64-release.json`, `fx8-default-after-x64-debug.json`,
  `fx8-full-after-x64-debug.json`: the `FX8` receipts of this change, written by
  `DxUi.EmbeddedTests.exe --fixture-receipt FX8@default|FX8@full Warp <file>` from the Release and Debug builds of the commit
  that adds them. Their hashes are of that commit's files (the gate tests included).
- `fx8-default-before-x64-release.json`, `fx8-full-before-x64-release.json`, `fx8-default-before-x64-debug.json`,
  `fx8-full-before-x64-debug.json`: the same command on commit `67f4761aa`, the parent of the first W7.1 commit, built in a
  separate worktree with only the build pins adjusted so that it builds beside this checkout (the vcpkg dependency baseline
  and the shared engine pin of the checkout). No product file differs from `67f4761aa`. Their hashes are of that commit's
  files; the counters introduced by the item do not exist there, so its receipts lack them.
- `gate-tests-x64-release.txt`, `gate-tests-x64-debug.txt`: the output of `DxUi.EmbeddedTests.exe --test-performance-fixtures`
  (Release, then Debug), which runs `TestFx8RebuildsOnlyTheEditedBlock`: every replay and editor line of section 1 of the
  receipt with its measured maximum and bound. The Debug run does not run `FX8` full through the editor.
- `parse-reuse-x64-release.txt`: the output of `DxUi.EmbeddedTests.exe --test-markdown-parse-reuse` (Release), which runs the
  parser gates (`TestFx8ParserInsertKinds`, `TestFx8ParseWorkPerInsert`, `TestFx8BlockStorage`) and `ParseFullPathPrice`: the
  per-site parser figures, the adversarial document at the cap, the first full parse's allocations, bytes, peak and
  retained bytes and the whole-text parse prices.
- `capacity-x64-release.txt`, `capacity-x64-debug.txt`: `DxUi.ControlTests.exe --no-activate --suite=EditorControls
  --test=TestSemanticProjectionPerInsertWorkAtCapacity`, the map's bytes against its display text plus spans at the cap.
- `negative-controls.txt`: for each of the 15 asserted lines, the first failing assertion of a run with its bound lowered
  below the measured value (or one unit added to the observed value, for a bound of 0), made with a temporary environment
  seam in the two gate test files that is not part of the commit.
- `suite-time-debug.txt`, `mode-parallel-debug.txt`: wall times of the Debug `Embedded` suite and of the
  `--test-performance-fixtures` mode, before and after, on a shared machine (not judged). The machine's locale writes the decimal
  comma and a space as the thousands separator: "1 103,2 s" is 1,103.2 s. The mode times are of the two programs started together.
