# W4.9 native partial present

Plan item `W4.9` of [the performance and motion plan](../../../Specs/Plans/WIP/PerformanceAndMotion_2026-11-13.md). A window
host paints and presents the paint region of `W4.10` and passes its rectangles to `Present1`; the contract is
[the Win32 host, "Partial present"](../../../Specs/Rendering/Rendering_Win32Host.md#partial-present).

- Source: the `(W4.9)` commit on branch `pm/w4-9-part2`, on integration tip `fac14d317` (which holds the disclosure chevron fix
  `5e39ca3ba` that this item's verifier found).
- Builds: x64 Debug (counters, the window frame verifier), x64 Release and x64 ASan Debug (gate tests); Windows 11 Pro
  10.0.26300.
- Adapters: WARP (Microsoft Basic Render Driver) and NVIDIA GeForce RTX 5080, both presentation modes.
- The machine was shared and busy (other builds and tests ran): timings below are rough; counts and pixels are exact.

## Gate

| Clause | Result | Evidence |
| --- | --- | --- |
| Native `FX1`: dirty-rectangle area per caret flip <= caret ink + 2 px | **Met**. Every flip is one partial present of one rectangle: editable field 60 px (ink 2 x 30, bound 128), multiline field 26 px (ink 1 x 26, bound 84); 12 flips per configuration, 516 px against a bound of 1,272, on WARP and the RTX 5080 in both modes (Release). | `TestPartialPresentFx1CaretFlipOnWarp`, `...OnHardware`; `gates-release.txt` |
| `W0.6` read-back of the presented image after every partial present: 0 differences, WARP and one hardware adapter, both modes | **Met**: 12 partial presents read back per configuration, 0 differences; buffer history 4 frames per configuration, 0 differences; clip at 120/144/168 DPI and the `Solid` shadow, 0 differences. | `TestPartialPresent*`, `TestWindowHostPresentedFrameAfterPartialPresentsIsCurrentOn*`; `gates-release.txt` |
| With the scroll rectangle, `FX9` at 120 Hz: 0 missed frames (`G6`) | **Open by scope**: `pScrollRect` is not used; waits for `W0.10`'s judged measurement. | |

The comparison tests' read counts (`[READS]`, hwnd-first and composition-first): all 1/1/1 except `FX5` on WARP, where the
composition read in the hwnd-first order needed 2 attempts (the compositor shows a frame up to one frame late).

## Window frame verifier over the Debug suites

`DXUI_FRAME_VERIFY=report`, one process per suite (`verifier-suites-on-debug.txt`; off: `verifier-suites-off-debug.txt`).

| Suite | Region frames verified | Mismatches | Schedule requests dropped by reference paints | Time on / off (s) |
| --- | ---: | ---: | ---: | --- |
| Rendering | 4,617 | 0 | 3,152 | 254 / 246 |
| Control | 664 | 0 | 35 | 30 / 24 |
| NewControls | 0 | 0 | 0 | 4 / 5 |
| Tree | 0 | 0 | 0 | 4 / 4 |
| Grid | 0 | 0 | 0 | 6 / 6 |
| WindowHost | 846 | 0 | 0 | 143 / 150 |
| Animation | 52 | 0 | 7 | 51 / 52 |
0 verified frames in NewControls, Tree and Grid means the window verifier never ran there, not that it found nothing: no
window host presents a region frame in those suites (inferred from the count; their tests capture whole frames or call `Paint`
directly). With
`DXUI_FRAME_VERIFY=0` the WindowHost suite still verifies 110 frames, made by the W4.9 tests that force the verifier. No
reference paint dropped an invalidation. The Rendering suite's unseen-motion parity test, which failed before the chevron fix,
passes: 10.7 s with the verifier, 4.4 s without. Over the seven suites the totals (492 s on, 487 s off) are within the busy
machine's noise. Animation's `TestUnseenMotionNativeDisclosureDoesNotJumpOnAHitchWhileSeen` failed with the verifier while its
clock hold read the clock at the start of each verified frame (3 of 3 runs; 3 of 3 passed with `DXUI_FRAME_VERIFY=0`); with the
hold taken at the frame's first reading it passes 3 of 3 with the verifier.

## A menu popup's presented image

`TestPartialPresentMenuPopupRowHighlightReachesThePresentedImage` (`popup-presented-debug.txt`): the gallery's split-button menu
opened with `ContextMenu::Show` from a non-activated owner, away from the real pointer. After the open and after the keyboard
highlight moves to rows 0, 1 and 2, the presented image equals the popup's whole frame (0 differences) on WARP and on the
default adapter. All those popup frames are whole frames (a row change invalidates the whole popup). A posted or sent
`WM_MOUSEMOVE` did not set the hovered row, so pointer hover, region frames on popup hosts, the blurred-backdrop shadow
growth, a backdrop recapture after a move and a popup's DPI change are covered only by the focus-taking Menu suites, which were
not run.

## Gallery

`gallery.ps1 -Configuration Release -Scale 100,125,150,200 -Warp -Tiles Button,Tree,Grid,ComboBox` (560 tiles), tip with the
chevron fix only against this item, with the real pointer at (410,371) in both runs (the gallery's own log line): 557 identical;
3 `button-split-open` tiles at 200 % differ in the hovered row's band. At that scale the pointer lies inside the open popup, and
a second render of this item's build differs from the first in 2 such tiles: the gallery's open-popup tiles show the row under
the real pointer, and whether the capture holds that hover varies from run to run (also seen in `button-dropdown-open` on the
base). No tile changes because of this item.
