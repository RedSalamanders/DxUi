# W9.2 video memory: receipt

Plan item `W9.2` of the [performance and motion plan](../../../Specs/Plans/Done/PerformanceAndMotion_2026-11-13.md).
Contracts: [Win32 host, "Video memory"](../../../Specs/Rendering/Rendering_Win32Host.md#video-memory),
[embedded D3D11, "Video memory"](../../../Specs/Rendering/Rendering_EmbeddedD3D11.md#video-memory),
[performance, "Video memory"](../../../Specs/Core/Core_PerformanceAndResources.md#video-memory).

- Hardware adapter: NVIDIA GeForce RTX 5080, driver 32.0.16.1714. WARP: "Microsoft Basic Render Driver".
- Build: x64 Debug, source of the W9.2 commit on base 5611e9f25. The machine was shared with other builds:
  wall times are recorded and not judged. Memory figures are judged.
- Measure: `IDXGIAdapter3::QueryVideoMemoryInfo`, local segment, this process's `CurrentUsage`, through
  `DxUi::QueryNativeVideoMemory` or the default adapter. WARP reports 0 for every reading (shown, minimized, budget
  48,170,229,760 B), so every memory clause is judged on the hardware adapter only.
- Scene: the `FX13` application (`Tests/Embedded/Embedded.Tests.PerformanceFixtureFx13.h`, `BuildApplication`) on a
  native `WindowHost` at 1920x1080 and 96 DPI. The window is shown off every monitor without activation, minimized with
  `SW_SHOWMINNOACTIVE`, restored with `SW_SHOWNOACTIVATE` and hidden with `SW_HIDE`.
- Reproduce: `DxUi.ControlTests.exe --no-activate --suite=WindowHost --test=<name>` for each `TestVideoMemory*` test named
  below (`Tests/Controls/Controls.Tests.VideoMemory.cpp`). For the embedded rows:
  `DxUi.EmbeddedTests.exe --fixture-receipt FX13@minimized-hardware Hardware <out.json>` and
  `--fixture-receipt FX5@default Hardware <out.json>`.

## Gate

| Clause | Measured | Verdict |
| --- | --- | --- |
| Hardware `FX13`: minimized native window <= 8 MiB (8,388,608 B) local video memory | 9,150,464 B in `HwndSwapChain` and in `CompositionSwapChain` | **NOT MET** |
| Hiding returns >= 90% of `surfaceBytes` on an owned device | `surfaceBytes` is the window's swap chain, 2 x 4 B per client pixel = 16,588,800 B. Hiding returns 9,158,656 B = **55.2%** of it, in both modes. Counted against what the window held above what its closed window leaves on the device (9,158,656 B), it returns 100%. | **NOT MET** as worded (55.2%). The words say "returns 90% of surfaceBytes", so the first reading is the clause. The second reading is given as a separate figure, not as a claim that the clause is met. |
| Embedded tests see 0 `Trim`, `ClearState` or `Flush` on the application's device | 0 in every embedded fixture run: `RunEmbedded` asserts `memory.deviceTrims == 0` and `memory.immediateContextFlushes == 0` over the whole run, hide and hint included. These counters count DxUi's own calls. What Direct2D does inside `ClearResources` is not observed. | met |

Beside the first clause, as separate figures:

- The device's floor: a D3D11 device that has presented keeps 8,921,088 B until it is destroyed. That is above the line
  on its own, and it is the same at 1280x720, 1920x1080 and 3840x2160.
- What the window and its content add over the floor while minimized: 229,376 B, Direct2D's glyph and layer caches.
- What the item returns: 9,158,656 of 18,309,120 B, the whole chain.
- The step that frees the chain is `ClearState` and `Flush` after the chain's release. That step did not exist before
  W9.2.
- A window that is created and never shown costs 0 B.

## Where the minimized number lives

`TestVideoMemoryReleaseStepsOnHardware`; both modes read the same.

| Step | Local video memory |
| --- | ---: |
| before any window | 0 |
| device baseline: native stack and a 1x1 chain, never shown (also after a trim and 5 compositor frames) | 0 |
| shown 1920x1080 | 18,309,120 |
| minimized, pre-W9.2 path (chain released by the zero-size rule only) | 18,309,120 |
| + 1 and + 5 compositor frames (`DwmFlush`) | 18,309,120 |
| + Direct2D `ClearResources(0)` | 18,309,120 |
| + `ClearState` and `Flush` | 9,461,760 |
| + `IDXGIDevice3::Trim` | 9,150,464 |
| + 30 compositor frames | 9,150,464 |
| minimized with W9.2 (content cleared, chain released, trim), and + 1, 5 and 30 compositor frames | 9,150,464 |
| restored | 18,309,120 |

What remains outlives the window (`TestVideoMemoryRemainderOwnerOnHardware`). An attached `EmbeddedHost` keeps the stack
(W2.4) on its own WARP device:

| Step | Local video memory |
| --- | ---: |
| shown | 18,309,120 |
| minimized with W9.2 | 9,150,464 |
| window destroyed, stack kept, 5 frames | 9,150,464 |
| + trim of the kept stack and 30 frames | 9,150,464 |
| + Direct2D purged under a 1-byte texture cap, flush, trim | 9,150,464 |
| + the stack's Direct2D device released, flush, trim | 9,015,296 |
| + `ReleaseRetainedNativeDeviceStack()` | 0 |

A simulated device loss while minimized also reads 0: it resets the stack. Ruled out along the way:

- the compositor's copy of the last frame: a 1x1 frame presented through the same chain resized with `ResizeBuffers`
  changed nothing, and that experiment is not in the product;
- the host's Direct2D device context: releasing it at minimize changed nothing, and that is not in the product either.

Bisection by scene (`TestVideoMemoryKeptBySceneOnHardware`). Each scene runs on a fresh stack kept by an `EmbeddedHost`.
The window is destroyed, the stack trimmed, then 5 compositor frames pass:

| Scene | 1280x720 | 1920x1080 | 3840x2160 |
| --- | ---: | ---: | ---: |
| clear and present only | 8,921,088 | 8,921,088 | 8,921,088 |
| + a filled rectangle | | 8,921,088 | |
| + one line of text | | 9,084,928 | |
| a rounded per-primitive layer mask / a layer with opacity / a rounded mask | | 9,015,296 | |
| the transient surface (shadow effect passes) | | 8,921,088 | |
| `FX13` | 9,150,464 | 9,150,464 | 9,150,464 |

The floor depends on the adapter and its driver, and DxUi promises no figure for it. W2.4's kept stack costs the same
floor on hardware once a popup has presented (about 8.9 MB). `DxUi::ReleaseRetainedNativeDeviceStack()` brings it to 0
when nothing else holds the stack.

Not built (option A): destroying the stack when the last chain goes. A minimized window would read 0, but every restore
would recreate the stack for every native host and popup of the thread. W2.4 measured about 105 ms from attach to the
first presented frame without a stack, against about 1.5 ms with one, on this hardware. Decision of the developer, 29 November 2026: "Keep the device". The alternative put to them was destroying the device and paying about 105 ms per restore. Everything else in this receipt is a reading made during the implementation, not a decision.

## Other numbers

- With an `EmbeddedHost` attached on its own hardware 1080p device (`TestVideoMemoryMinimizedWithEmbeddedHostAttachedOnHardware`):
  - the application's device alone: 8,843,264 B;
  - shown: 27,152,384 B; minimized: 17,993,728 B; returned: 9,158,656 B;
  - the native share is 9,150,464 B, the same as what a closed window leaves. W2.4's retention adds nothing to the
    minimized window.
- Stated limits (`TestVideoMemoryStatedLimitsOnHardware`):
  - A child host (1898x1024) whose top-level window is minimized keeps its chain: 17,260,544 B, the same as shown.
  - A 1920x1080 window under `WM_SETREDRAW FALSE` keeps its chain: 18,309,120 B, the same as shown.
- Restore cost (`TestVideoMemoryRestorePresentsAWholeFrame`, 5 restores each, Debug; "without" is the same binary with
  `SetUnseenVideoMemoryReleaseForTest(false)`):

  | Adapter, mode | Without W9.2 | With W9.2 |
  | --- | --- | --- |
  | WARP, HWND | 3.90 ms; 445 C++ allocations; 1 chain; 22 device objects | 4.23 ms; 445; 1; 22 |
  | WARP, composition | 3.74 ms; 445; 1; 22 | 3.75 ms; 445; 1; 22 |
  | hardware, HWND | 6.79 ms; 445; 1; 22 | 5.14 ms; 445; 1; 22 |
  | hardware, composition | 6.63 ms; 445; 1; 22 | 7.56 ms; 445; 1; 22 |

  Every restore renders once and presents once. The trim adds no object and no allocation to the restore. A minimized
  window already released its chain before W9.2, so the chain creation is not new. Wall times are not judged.
- Stale first image after a restore (same test, 5 restores each in one window). The first read after a restore of
  `CompositionSwapChain` can show an older image; the second read matches. What was measured, in an independent bounded
  study (hardware and WARP, 8 fresh windows per row; the counts are noisy in both directions and are not a rate):
  - It happens on the first restore of a fresh window after a minimize, with and without W9.2: WARP 4 of 8 without,
    8 of 8 with; hardware 8 of 8 without, 6 of 8 with.
  - Over repeated restores of one window it is about 1 in 20; the earlier "1 of 5" of this test is a count of 5 restores of
    one window.
  - It never happened after a show after a hide (`TestVideoMemoryShowAfterHideCost`: 0 of 5 in every row), and never in
    `HwndSwapChain` mode.
  - What is known of the stale image (a 480x320 scene window on WARP, 153,600 pixels): the first read after the first
    restore of a fresh composition window differs from the current frame in about the same number of pixels whatever
    changed while minimized (a DPI change 106,112, a theme change 106,112, nothing 106,112, the label's text only
    106,100), and the second read equals it. It does not happen in `HwndSwapChain` mode or after a hide and show.
  - One first read, saved once and looked at (label text changed while minimized): it shows the current frame, the new
    text included, over white instead of over what lies behind the window. The pixels that differ are the ones the
    frame leaves transparent or partly transparent. So it is not an older frame of the window; what draws the white is
    not identified.
  - The cause is **not shown**. A guess, not checked: the compositor's restore animation of a composition visual.
    Nothing here observed the compositor.
  - W9.2's rule (a new composition chain becomes its visual's content, and is committed, only after its first presented
    frame) does not change it, and the item does not claim it fixed. The rule is kept so that the compositor is never
    handed a chain without a frame.
- Idle trim, not built (`TestVideoMemoryTextureCapAndIdleTrimOnHardware`): `ClearResources(0)` and `Trim` on a shown, idle
  window return 0 B on `FX5` (720p and UHD at 192 DPI) and on `FX1` (800x600, and 1600x1200 at 192 DPI), and 49,152 B on
  `FX13`. The next whole frame then creates no object and makes no allocation more than a normal one:
  - `FX5`: 23 allocations and 0 objects either way; 8.30 ms against 6.60 ms after the trim;
  - `FX13`: 0 and 0; 1.22 ms against 5.26 ms after the trim (not judged).

  The trim returns nothing worth a trigger, and a trigger would break G1.
- Direct2D texture cap: Direct2D's default is 134,217,728 B and DxUi's is 33,554,432 B. Steady local use minus the chain
  and minus the floor, which bounds what Direct2D holds:

  | Fixture | Direct2D above the floor |
  | --- | ---: |
  | `FX5` 1280x720 | 720,896 |
  | `FX5` 3840x2160 at 192 DPI | 720,896 |
  | `FX1` 800x600 | 583,680 |
  | `FX1` 1600x1200 at 192 DPI | 1,253,376 |
  | `FX13` 1920x1080 | 1,384,448 |

  The cap leaves more than 23 times the largest. The measured steady phases do the same work under DxUi's cap and under
  Direct2D's default: renders, paints, objects created, bitmaps, effects, command lists, layouts, shadow passes and C++
  allocations are equal. `FX9` (embedded only) was not measured on a native window.
- Embedded rows (`FX13@minimized-hardware`, `FX5@default`, hardware). Both rows are kept as recorded exceptions; neither
  is met:
  - `FX13`: hidden 26,906,624 B; after `ClearCachedResources()` 26,906,624 B; after the application's own `ClearState`
    and `Trim` 17,997,824 B. DxUi's share, the 8,294,400 B surface, is returned once the application submits. The
    remainder is the application's: its 1080p target and its device's floor.
  - `FX5`: hidden 24,940,544 B; no hint (the scenario attaches its own host); after the application's trim 13,082,624 B,
    all of it the application's.
- No budget-change notification is built: it would need a wait armed while the window is idle (G1).

## Corrections after review

x64 Debug, the same hardware and driver, on a shared machine (wall times are not judged). Every figure below is shown by a
test run; what is only inferred is said so.

- **A window unseen beside shown windows** (`TestVideoMemoryUnseenBesideShownWindowsReturnsItsChainOnHardware`, 1080p
  window, other windows 320x200 shown and idle). Before the correction a window hidden beside a shown idle window
  returned 0 B (shown 18,898,944 B, unseen 18,898,944 B) until that window presented; a minimize was returned only
  through a second discard of its zero-size report. Cause, shown by an experiment: Direct3D destroys a released object
  at a flush, the trim (the only flush after the release) is skipped while a host holds a chain, and the flush inside
  the release runs before the chain is released. After the correction every case returns 8,847,360 B (the window alone
  on its thread returns 9,158,656 B; the test asks for 90% of that), in both modes, for a minimize and a hide, beside 1
  and 2 shown windows, with 0 trims and 2 flushes. The 311,296 B between alone and beside is probably what the trim, skipped
  here by design, returns (inferred; not isolated).
- **Counters of each unseen transition** (`TestVideoMemoryUnseenTransitionsReleaseAndTrimOnce`, WARP, both modes alike).
  Alone on its thread:

  | Transition | released | trims | clears | flushes | chains created |
  | --- | ---: | ---: | ---: | ---: | ---: |
  | minimize | 1 | 1 | 1 | 2 | 0 |
  | hide of the minimized window | 0 | 0 | 0 | 0 | 0 |
  | show minimized | 0 | 0 | 0 | 0 | 0 |
  | restore | 0 | 0 | 0 | 0 | 1 |
  | hide | 1 | 1 | 1 | 2 | 0 |
  | `SetWindowPos` hide of the hidden window | 0 | 0 | 0 | 0 | 0 |
  | show, `SetWindowPos(SWP_SHOWWINDOW)` show | 0 | 0 | 0 | 0 | 1 |
  | minimize, hide, show minimized, restore (the sequence) | 1 | 1 | 1 | 2 | 1 |

  Beside another shown window: minimize 1 released, 0 trims, 0 clears, 2 flushes; hide of the minimized window all 0;
  hide 1 released, 0 trims, 0 clears, 2 flushes. The two flushes are the one inside the release and the one after it.
  Before the correction (the same test against the uncorrected release; log kept with the run): the hide of a minimized
  window made 2 trims, 2 clears and 3 flushes the first time (a minimize and that hide together trimmed 3 times) and 1
  trim, 1 clear and 1 flush the second time. The extra flush of the first one was the zero-size report a hide of a
  minimized window sends (shown by a stack at the flush); a host with no chain and no target now skips its discard.
- **A show after a hide** (`TestVideoMemoryShowAfterHideCost`, 5 shows each, per show; wall times on a shared machine, not
  judged). A hidden window used to keep its chain; now each show creates a chain and presents a whole frame. "Without" is
  the same binary with `SetUnseenVideoMemoryReleaseForTest(false)`:

  | Adapter, mode | Without W9.2 | With W9.2 |
  | --- | --- | --- |
  | WARP, HWND | 1.72 ms; 0 C++ allocations; 0 chains; 0 device objects; 0 renders; 0 presents | 4.50 ms; 52; 1; 22; 1; 1 |
  | WARP, composition | 1.55 ms; 0; 0; 0; 0; 0 | 4.15 ms; 52; 1; 22; 1; 1 |
  | hardware, HWND | 1.57 ms; 0; 0; 0; 0; 0 | 5.48 ms; 52; 1; 22; 1; 1 |
  | hardware, composition | 1.66 ms; 0; 0; 0; 0; 0 | 5.51 ms; 52; 1; 22; 1; 1 |

  The Release build of the same test reads 1.68 to 1.87 ms per show without W9.2 and 3.52 to 3.83 ms (WARP) and 5.04 to
  5.18 ms (hardware) with it; the chain, device-object, render and present counts are the same as above (C++
  allocations are counted in Debug builds only).

  An application that hides and shows a window often pays this on every show, in exchange for the video memory the hide
  returns. The image after the show equals the image before the hide in every row, and its first read was never stale.
  No behaviour was changed for it.
- **Non-local video memory while minimized** (`TestVideoMemoryMinimizedWindowWithinBudgetOnHardware`, both modes): 1,605,632 B.
  An independent reading of the same state was 1,736,704 B; the 131,072 B between the two runs is not explained and no
  figure is judged on it.
- **Composition content commit that fails** (`TestVideoMemoryCompositionCommitFailureRetries`, the failure injected through
  a diagnostics-only seam): the retry is armed at 16 ms, a second failure at 32 ms, the third commit succeeds, nothing stays
  armed, and the window shows its frame.

## Second corrections

x64 Debug (and ASan Debug where said), the same hardware and driver, 1 December 2026, on a shared machine.

- **A hide made while a frame is drawn** (`TestVideoMemoryHideFromPaintReleasesAfterTheFrame`, WARP, both modes; a control's
  `Paint` calls `ShowWindow(SW_HIDE)`, `SetWindowPos(SWP_HIDEWINDOW)` or `ShowWindow(SW_SHOWMINNOACTIVE)` on its own window).
  Before: the release ran inside the frame and the frame presented through the released chain (ASan Debug: access
  violation at the frame's `Present`; the minimize crashed there before W9.2 too, through the zero-size discard). After:
  in all six cases the frame presents nothing, the chain is released once after it (1 release, 1 trim, 0 presents), and
  the show presents the whole frame (HWND on the first read; composition on the first read after a hide, on the second
  after a minimize, as any first restore of a fresh composition window).
- **The other entries of that shape** (`TestVideoMemoryTeardownFromPaintWaitsForTheFrame`, WARP, both modes, ASan Debug):
  before, a simulated device loss, a destroy of the window and a presentation-mode change from `Paint` each ended in an
  access violation in the frame's `EndDraw` (the device context was gone); a DPI change presented the frame it was
  delivered in (2 renders, 2 presents), drawn partly at the old scale into a target let go during the draw; a nested
  paint did not crash. After: none crashes, the DPI frame presents nothing (2 renders, 1 present), the device-loss frame
  presents nothing and the next one recovers, the destroyed window holds no chain and the other window of its thread
  presents its whole frame, and every case ends presenting the whole, right frame. Not changed here: a window that has
  presented through an HWND chain shows nothing of a composition chain attached to it afterwards, from `Paint` or outside
  any frame alike (153,371 of 153,600 pixels differ after 30 reads); the test changes the mode from composition to HWND
  only.
- **A window hidden beside a shown window that then closes** (`TestVideoMemoryUnseenWindowHoldsTheFloorOnHardware`, FX13 at
  1080p, the other window 320x200; floor, what the closed window leaves: 9,150,464 B in both modes). Before: after the
  shown window closed the hidden one held 9,723,904 B (HWND, 573,440 B above the floor) and 9,854,976 B (composition,
  704,512 B above), 0 trims: the trim runs only from a host's own unseen transition, and the hidden host had already
  released. After: 9,150,464 B (0 B above) and 9,281,536 B (131,072 B above), 1 trim, within the restated 256 KiB. Ten
  minimize and ten hide cycles in each mode held 0 B above the floor every time (the committed test runs three).
  `TestVideoMemoryOwedTrimGivenWhenTheLastChainCloses` (WARP, counters) gives the trim's rules: 1 trim at the close;
  0 when the hidden window was shown again first, or when the other window's own minimize trimmed first, or when the
  hidden window was destroyed first.
- **The commit failure seam**: it used to replace the result after the real `SetContent` and `Commit` had succeeded, so the
  window showed its frame while the "failure" was armed (0 pixels differed on the first read). Now it makes no
  `SetContent` and no `Commit`: while the injected failure stands the window shows nothing of the chain (40,082 pixels
  differ after 30 reads), and it shows its frame once the third commit has succeeded.
