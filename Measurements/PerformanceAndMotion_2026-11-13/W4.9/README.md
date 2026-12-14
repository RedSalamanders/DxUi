# W4.9 native partial present

Plan item `W4.9` of [the performance and motion plan](../../../Specs/Plans/Done/PerformanceAndMotion_2026-11-13.md). A window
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
| With the scroll rectangle, `FX9` at 120 Hz: 0 missed frames (`G6`) | **Not part of this step**: the scroll rectangle (`pScrollRect`) is not built here and was moved to a later step by the developer on 30 November 2026. | |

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
directly). This does not mean a `Tree` or a `Grid` paints no region frame: a control that covers more than half its window
makes each of its own changes a whole frame (the over-half rule), and a region frame meets it only when a smaller control
beside it changes. In the duty-to-invalidate tests below, where the tree or grid covers 280 of 360 DIP, every change of
the control presented 86,400 pixels (the whole 360 x 240 window; the reason is inferred from the size, the reason counters were
not read) and the marker's change beside it one region frame. With
`DXUI_FRAME_VERIFY=0` the WindowHost suite still verifies 110 frames, made by the W4.9 tests that force the verifier. No
reference paint dropped an invalidation. The Rendering suite's unseen-motion parity test, which failed before the chevron fix,
passes: 10.7 s with the verifier, 4.4 s without. Over the seven suites the totals (492 s on, 487 s off) are within the busy
machine's noise. Animation's `TestUnseenMotionNativeDisclosureDoesNotJumpOnAHitchWhileSeen` failed with the verifier while its
clock hold read the clock at the start of each verified frame (3 of 3 runs; 3 of 3 passed with `DXUI_FRAME_VERIFY=0`); with the
hold taken at the frame's first reading it passes 3 of 3 with the verifier.

## The duty to invalidate: the verifier's outside check

The window frame verifier also checks outside a region frame's rectangles: from the swap chain's buffer history it predicts
the image the frame will present and requires it to equal the whole frame; a pixel that does not is a visible change that no
invalidation reported. Its negative control (`TestPartialPresentVerifierReportsAVisibleChangeWithoutAnInvalidation`) changes
one 24 x 24 cell without an invalidation: 576 stale pixels are reported in the first region frame elsewhere and in the next,
and in a frame after a silent change of the previous frame's own rectangle; nothing after a capture between frames or after a
whole frame. The inside check's own negative control in the same test (a control that paints 6 x 6 pixels past the 2 x 2 it
declares, inside the frame's rectangle) is reported as exactly 36 pixels inside the region. Both run in both presentation
modes on WARP, with the verifier on or off for the rest of the program.

**Census.** With the outside check in report mode over the whole Debug list (29 to 30 November 2026), the existing tests made
no missed invalidation in the library. Two reports came from tests that make them on purpose: the presented-frame test's own
negative control (`TestWindowHostPresentedFrameAfterPartialPresentsIsCurrentOn*`, 5,120 pixels, now asserted) and
`TestPartialPresentClipIsExactAtFractionalScales`, which changes the whole scene and repaints one rectangle (the check is off
there through its test hook).

**Missed invalidations found by new tests.** The census can find only what the tests change, so presented-image tests were
written for programmatic and UI Automation paths: each makes one change, lets the frames it asked for paint, then repaints a
small marker far from it and reads the presented image. Each defect below failed first and passes after its fix.

| Path | Stale pixels before the fix (hwnd / composition) | Fix |
| --- | --- | --- |
| `Tree::RequestSelectVisibleItem` | 24,139 (an earlier probe, hwnd) | `SelectVisibleIndex` invalidates |
| `Tree::RequestAddVisibleItemToSelection` | 21,937 / 20,065 (the fix reverted) | the same |
| `Tree::RequestRemoveVisibleItemFromSelection` | 7,242 / 7,187 | invalidates |
| `Grid::RequestSelectRow` (and UI Automation `Select`) | 6,072 / 12,144 | `SelectRow` invalidates |
| `Grid::RequestRemoveRowSelection` | 6,072 | invalidates |
| `Grid::EnsureRowVisible` | 13,221 / 12,036 | invalidates when the scroll changed |
| `Grid::ApplyColumnLayout` | 9,067 (widths) / 1,082 (order) | invalidates |
| A `Grid` cell's UI Automation `ScrollIntoView` (`RevealColumn`) | 14,004 / 11,886 | invalidates when the scroll changed |
| `RichTextEditor::SetCodeTokenizer` | 273 / 216, with no frame at all | invalidates |
| `TooltipLayer` in a control tree: `SetTooltip` shown, new text, moved; `Clear` | 2,920; 4,270; 8,540; 4,270 (both modes) | unbounded reach while it has text; `SetTooltip` and `Clear` invalidate before and after |
| The same layer: `SetTooltipDelayed` of the shown text at a new origin; of another text that waits, then `Clear` | 5,840 with no present; 2,920, and 2,920 still after the `Clear` (both modes) | every method that changes what it draws invalidates where it was before the change and where it is after it |
| The same layer: a delayed show | never shown (no present in 400 ms) | it asks its host for its show and hide deadlines and stays visible, painting nothing, while its show waits |

Clean, no change: the other `Tree` and `Grid` setters tested, the UI Automation actions of `Tree` items (`Select`,
`SetFocus`, `Expand`, `Collapse`, `AddToSelection`, `RemoveFromSelection`), `Grid` rows and cells, `Button`, `Checkbox`,
`Toggle`, `RadioButton`, `Slider`, `TextField` and tab items, and a `RichTextEditor` source presentation change re-entered from
its capture release (the application's handler replaced the text, 2 of 2 runs). The tests are
`TestInvalidationDuty*` in the WindowHost suite.

**Cost** (`verifier-outside-check-cost-debug.txt`; x64 Debug, one process per suite, on then off back to back, a shared
machine, so rough):

| Suite | Time on / off (s) | Verified |
| --- | --- | ---: |
| Rendering | 288.4 / 268.5 | 4,469 |
| Control | 72.5 / 41.7 | 2,546 |
| NewControls | 4.3 / 4.3 | 0 |
| Tree | 4.2 / 4.2 | 0 |
| Grid | 7.0 / 6.8 | 0 |
| WindowHost | 369.4 / 417.2 | 1,227 |
| Animation | 52.1 / 52.9 | 52 |

Over the seven suites 798 s with the verifier and 796 s without; no suite doubles. Control grows most (x1.74; a first series:
71.1 / 43.9), in `TestRandomizedTwinScenesAgreeWithTheEagerPass` (+14.7 s) and three `FX12` form tests (+3.3 to +4.3 s each),
which present many whole frames: to know the presented image the verifier reads the back buffer of every whole frame while it
is on (inferred: the outside check has no switch of its own to time it alone). WindowHost's difference is the noise of its
hardware-adapter tests (`TestPresentationModeComparisonOnHardware` took 21 s with the verifier and 73 s without).

**Many scattered clip-dependent drawings**
(`TestPartialPresentScatteredClipDependentDrawingsMatchWholeFramesInHwndMode` and `...InCompositionMode`, x64 Debug, WARP, an
800 x 480 view, popup shadows at seeded random places, 40 steps of a small move or one to four marker repaints): every frame
equals the whole frame (no verifier report; the presented image equals a whole draw every 8 steps), but merged unions of
distant drawings can take a region past half the view, so frames turn whole. Whole frames of 40, the same in both modes:

| Drawings | Whole | A cut drawing | A region over half the view |
| ---: | ---: | ---: | ---: |
| 17 | 8 | 8 | 0 |
| 24 | 4 | 4 | 0 |
| 48 | 36 | 2 | 34 |
| 100 | 40 | 0 | 40 |
| 200 | 40 | 0 | 40 |

**Whole-frame counters.** A window hidden with `SetWindowPos` and shown again receives no `WM_SHOWWINDOW`; the hide released its
chain ([video memory](../../../Specs/Rendering/Rendering_Win32Host.md#video-memory)), so its whole frame counts once, under the buffer
reset (`frame.wholeFramesBufferReset`); `ShowWindow` counts the show (`frame.wholeFramesShown`)
(`TestPartialPresentWholeFrameReasonsCountOnce`).

**Eight scattered rectangles** (`TestPartialPresentScatteredRectanglesWalkTheTreeOncePerRectangle`, Debug): a region frame of k
rectangles walks the tree k times. On `FX12`'s 10,000-control form, 8 rectangles cost 80,080 culled visits and 29 `Paint`
executions against 10,010 and 180 for a whole frame; on `FX5`, 236 and 32 against 91 and 91. Not judged: which is faster (a
visit and an execution do not cost the same, and the counters cannot say by how much). No rule merges rectangles.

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
