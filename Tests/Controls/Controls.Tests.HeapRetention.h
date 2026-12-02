#pragma once
// W9.5 heap retention, native window clauses (Specs/Core/Core_PerformanceAndResources.md, "Heap retention"), measured in
// fresh processes of this executable, step by step, on the hardware adapter and on WARP (Tests/README.md, "Performance
// fixtures"). As restated on 29 November 2026 (the device is kept while a window is hidden), with the idle bound of the
// developer's decision of 2 December 2026 (9 MB from 30 November until then), judged on the hardware adapter: FX13, after the
// second hide private bytes within 1 MB of after the first hide; an idle native window at most 10 MB (10,000,000 B) private
// above its device stack at 1080p (G13),
// the device stack's own cost recorded per adapter and not bounded. On WARP the same figures are recorded, not judged. The
// original clauses (after hide within 1 MB of pre-show; idle at most 8 MB above process entry) are reported beside them. A
// verdict is printed, never a test failure; an invalid measurement fails (Specs/Testing/Testing_Validation.md).

// Records process entry: private bytes, working set and the heap walk, before any DxUi call of the test runner. The first
// statement of wmain. Allocates nothing.
void CaptureHeapRetentionProcessEntry() noexcept;

// The whole W9.5 command line of this executable, -1 when the arguments are none of its own, otherwise the exit code:
// - the child side, --heap-retention-child Hardware|Warp|BareHardware|BareWarp <idleSeconds> <output> --no-activate;
// - --heap-retention <output.json> <runs> <idleSeconds> --no-activate: `runs` fresh child processes on the hardware adapter
//   and as many on WARP; writes every step of every run and the clauses' figures. 0 on success, 2 on bad arguments, 1 when a
//   child fails;
// - --heap-retention-bare with the same arguments: the attribution experiment, fresh children that create a Direct3D 11
//   device, a Direct2D device context, a DirectWrite factory and two 1080p targets without any DxUi object or window, step
//   by step, then release every device object and create the device again, twice.
// One call from wmain, not inlined: wmain's frame is the main thread's, under every test of the runner, and the Debug frame
// grows by every local and temporary its own body holds (EditorControls' 128 KiB stack-headroom test runs below it).
__declspec(noinline) int RunHeapRetentionCommandLine(int argc, wchar_t** argv);

// The gate tests of the WindowHost suite: five fresh processes each, every value and the spread reported.
void TestHeapRetentionNativeWindowOnHardware();
void TestHeapRetentionNativeWindowOnWarp();
