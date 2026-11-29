# W9.2 video memory: receipt

Plan item `W9.2` of the [performance and motion plan](../../../Specs/Plans/WIP/PerformanceAndMotion_2026-11-13.md).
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
- Stale first image after a restore (same test):
  - `HwndSwapChain`: 0 of 5 first reads stale, on both adapters, with and without W9.2.
  - `CompositionSwapChain`: 1 of 5, on both adapters, with W9.2's rule and without it; the second read always matches.
  - So the W0.9 observation reproduces at the same rate. W9.2's rule (a new composition chain becomes its visual's
    content, and is committed, only after its first presented frame) does not change it, and the item does not claim it
    fixed. The rule is kept so that the compositor is never handed a chain without a frame.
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
