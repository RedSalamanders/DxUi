# W0.10 Scroll prototype, three ways (draft)

> **Draft.** Every number below is a placeholder until the judged run of `performance-scroll.ps1` writes `receipt.json` in this
> folder. Placeholders are written **[judged: pending]**. The prototypes exist only on the branch
> `pm/w0-10-scroll-prototype-step3` (ported on 6 December 2026 onto `main` at `9fb10d3a5`, after `W4.9`, `W4.10`, `W8.3` and
> the explicit state machines of pull request 388 landed; the first prototype, `97a283463` on `pm/w0-10-scroll-prototype`, was
> written before them). They are never merged. This folder keeps the receipt alone.

## Question

Plan item W0.10 (`Specs/Plans/WIP/PerformanceAndMotion_2026-11-13.md`) asks which of three ways to scroll `FX9` at 120 Hz holds
0 missed frames (budget `G6`), at what UI-thread CPU (`W0.2`'s clock) and memory (`W0.3`'s fields). Its decision rule picks what
`W4.9` (its third gate clause, the scroll rectangle, moved to step 3) and `W5.9` build:

- if (b) gives 0 missed frames, `W4.9` carries the scroll rectangle and `W5.9` serves transforms and opacity, not scrolling;
- if only (c) does, `W5.9` adds scroll layers under a surface budget the developer approves (`W9.8`) and `W4.9` does not add the
  scroll rectangle;
- if (a) already does, neither adds scroll-specific work.

## Scenario

`FX9`, default variant (`Tests/Embedded/Embedded.Tests.PerformanceFixtureFx9.h`): 1280x720 at 96 DPI, a `Grid` over a synthetic
100,000-row, five-column model at (8, 8)-(840, 712) DIP, revealed at its middle row, beside a 10,000-row `Tree`; reduced motion.
The fixture's warm-up and hover phases run first, then its grid phase: one wheel notch down at the Grid's centre per frame. A
notch scrolls three rows of 24 DIP, 72 px, snapped to a row boundary.

- Window host: each frame waits for the host's frame credit (the latency-1 waitable chain of `W3.6`), then sends `WM_MOUSEWHEEL`,
  renders and presents. 1,200 frames per run (10 s at 120 Hz).
- Embedded host: `W0.2`'s frame timing method (`DxUi.EmbeddedTests.exe --timing-method <report> FX9 Dirty Hardware auto 1200 2000`)
  on the same phase; the application side of the method prepares and composites each frame.

Source commit, build profile (x64 Release), adapter and driver, display refresh rate, power scheme and OS build are in
`receipt.json` ([judged: pending]).

## The three variants on today's present path

What the product does today (variant (a), switch off, unchanged by the port): a Grid wheel scroll invalidates the Grid's extent
(declared as the Grid's own scroll for UI Automation since `W8.3`). On the window host that region is 63% of the view, over the
half above which `W4.10` makes a region whole, so every scroll frame is a whole repaint and a whole `Present`; `W4.9`'s
dirty-rectangle `Present1` never runs for it. On the embedded host the same rule makes every scroll preparation a whole repaint
(a Debug `--timing-method FX9 Dirty` run with the switch off verified 0 region frames; with the band, 300 of 300). So today's
region path does not already do what (b) sets out to test: (b) still differs from (a).

| | Window host | Embedded host |
| --- | --- | --- |
| (a) whole repaint | Today's path, switch unset: the scroll frame is whole (region over half the view) and presents with `Present`. | Today's path: the Grid's region is made whole; the whole surface is repainted. |
| (b) band | A frame whose only invalidations since the last frame were the Grid's whole-pixel vertical scroll (and, when the hover moved to another row under the still pointer, that row change) becomes a `W4.9` region frame whose rectangles are the exposed band with the edge row beside it, the other edge row, any re-hovered rows and the scrollbar column. The region path paints them as any region frame (each rectangle cleared and painted under its own aliased clip, `W4.10` culling; its ink-escape and clip-dependent fallbacks still make the frame whole) and presents through `Present1` with those dirty rectangles plus `pScrollRect` (the destination: the rows between the edges less the band) and `pScrollOffset` (0, -dy). The runtime copies the scrolled rows and the previous frame's other updated areas. | The same frame copies the body's retained rows by -dy inside DxUi's surface during preparation, through a scratch texture of the body's size (D3D11 refuses a copy within one subresource), then replaces the preparation's region (which `W4.10` made whole) with the band, edge rows, re-hovered rows and scrollbar, and the region path repaints them. |
| (c) layer | `CompositionSwapChain` only. The Grid's body is drawn into an `IDCompositionVirtualSurface` 2^14 rows tall, a child visual of the swap chain's visual, clipped to the body and offset by the scroll; it starts in the surface's middle and is rebuilt (the whole body drawn again) when the scroll nears either end, about every 100 frames of FX9's step. A scroll frame is a region frame of the two edge rows and the scrollbar (no scroll rectangle), presented with `Present1`; after the swap chain's paint the exposed band is drawn into the surface, the visual moves, the surface is trimmed to the body plus one page above and below, and DirectComposition commits after the present. Any other frame removes the layer and is whole (a region frame would leave the swap chain's stale rows under the body visible); the next scroll frame rebuilds it. | Not applicable: the embedded host owns no DirectComposition (`A3`). |

A taller surface is not exact: the compositor samples it through single-precision normalized coordinates; the first prototype's
pixel check saw every other frame shifted by half a pixel at 2^24 rows and text edges off by 2 to 5 levels at 2^20 rows (WARP).

The body's first and last pixel rows are never moved: the Grid's border is drawn half a pixel into the body's last row, so those
two rows are repainted on every scroll frame. On the embedded host a wheel event carries the pointer, so FX9's hover moves to the
row now under the still pointer at every notch; the Grid names the two rows whose hover changed and (b) and (c) repaint them where
they are after the scroll (on the window host `WM_MOUSEWHEEL` does not move the hover). Any frame with another change (focus,
layout, a tooltip, a scrollbar hover, a resize, a device loss, a first frame), a scroll by a fraction of a pixel, or a scroll of
at least the body's height less its two edge rows is as without the switch. While the switch is on (either value), `Grid::Paint`
also skips body rows its clip misses; `main`'s Grid still paints every visible row in each region rectangle.

### What the port had to redo because of W4.9 and W4.10

- The first prototype painted its own rectangles in a branch beside the whole paint and called `Present1` itself. On today's code
  the prototype frame is a region frame: the prototype only chooses the rectangles (instead of the region's) and adds the scroll
  rectangle to the region path's `Present1`. So the band now inherits `W4.9`'s present-failure handling (a failed present makes the
  next frame whole), its fallbacks, `W9.5`'s per-region text layout release and the work counters (`frame.pixelsPainted` now
  counts a band frame as its rectangles, not as whole).
- The `W4.9` Debug frame verifier checks a prototype frame inside its rectangles (equal to a whole repaint) and outside them
  (untouched), but its model of the presented image knows no scroll rectangle or layer: the port erases its record of the
  presented image before a prototype frame, so the next frames are not checked against a wrong prediction. The presented image is
  checked by the prototype's own test below.
- In (c), a non-scroll frame that removes the layer is forced whole, since `W4.9` would otherwise present a region over a swap
  chain whose body rows are stale.
- The embedded band passes the region to `W9.5`'s text layout scope as a region (the first prototype started a whole generation).

## What was measured, and how

| Field | Method |
| --- | --- |
| Missed frames (window host) | DXGI frame statistics of the swap chain read after every present (`WindowHost::DebugGetPresentStatisticsForTest`, as `W3.6`'s hardware test does): `PresentRefreshCount` delta less `PresentCount` delta between two displayed presents of the grid phase: the first sample whose displayed present lies past the phase's first 8 presents (the swap chain's queue at its steady depth) and the sample read after four compositor flushes past the phase's last frame (the phase's final present, or one of its last few when the compositor is behind); the frame count is the presents between them (method `dxui-w010-missed-v2`, `TestScrollPrototypeMissedFrameWindow`). The first judged run (7 December 2026) took its first sample while the preamble's last present was still the one displayed, so every run counted the idle refreshes before the phase (3 at least) and 0 was unreachable; its reports are never judged. The `W0.8` trace's present records are kept beside them (present results; intervals over 1.5 refresh periods, `latePresentIntervals`, in every run, summary and console line). |
| Composition evidence | Each run records the compositor clock measured from `SyncRefreshCount` and `SyncQPCTime`, the present results (occluded, failed) and the presents displayed; the runner refuses to judge a run that was not composed at 120 Hz. |
| Frames over budget (embedded host) | The embedded host has no swap chain and sees no vertical blank, so missed frames cannot be measured there. A frame is over budget when its CPU submission (prepare and composite) or its GPU time exceeds 8.33 ms. This is a stated proxy, never missed frames. |
| UI-thread CPU | `QueryThreadCycleTime` around input, render and present of each frame (the wait for the frame credit excluded), median and 95th percentile, converted to ms at the measured time-stamp counter rate; beside it the host's own render and Present wall times (`DxUi::SetFrameMetricSink`), pixels painted per frame (`frame.pixelsPainted`, plus the prototype's own `bandPixels`, which include the layer's draws) and accessibility snapshot builds; embedded: the method's preparation and composition cycles. |
| Resident and video bytes | Private bytes and working set (`GetProcessMemoryInfo`); local and non-local video memory (`IDXGIAdapter3::QueryVideoMemoryInfo`, `W0.3`); (c): the layer's drawn and kept area times 4 B (an estimate: no API reports a virtual surface's tiles); (b) embedded: the scratch texture's bytes (2,204,160 B for FX9), which count as the view's memory. |
| Pixels | Before any timing, `TestScrollPrototypePresentedImageEqualsWholeRepaint`: after every scroll step the presented image of (b) and (c) equals that of a reference window stepped identically and repainted whole, read with the `W0.6` capture (`Tests/Support/Support.Tests.PresentedWindowCapture.h`), on WARP and the hardware adapter, in each mode the variant supports. The embedded band is checked by the `W4.10` frame verifier of the Debug test program, which compares every region frame with a whole repaint. |

Five runs per case, interleaved, each in a fresh process; the order of the window cases rotates every round.

### Pixel checks on the port (6 December 2026, x64 Debug, not timing)

| Case | Adapter | Steps | Differing steps | Band or layer frames |
| --- | --- | --- | --- | --- |
| (b) HwndSwapChain | WARP, RTX 5080 | 34 each | 0 | 30 of 30; the 4 page steps whole |
| (b) CompositionSwapChain | WARP, RTX 5080 | 34 each | 0 | 30 of 30; the 4 page steps whole |
| (c) CompositionSwapChain | WARP, RTX 5080 | 120 each | 0 | 116 of 116; 5 layer builds |
| (b) embedded, `--timing-method FX9 Dirty`, 240 frames | WARP, RTX 5080 | 300 region preparations each | 0 verifier mismatches | 300 |

## Results

| Case | Missed frames (5 runs) | UI-thread CPU per frame, median / p95 | Private bytes | Video memory, local | Prototype bytes |
| --- | --- | --- | --- | --- | --- |
| (a) HwndSwapChain | [judged: pending] | [judged: pending] | [judged: pending] | [judged: pending] | none |
| (b) HwndSwapChain | [judged: pending] | [judged: pending] | [judged: pending] | [judged: pending] | none |
| (a) CompositionSwapChain | [judged: pending] | [judged: pending] | [judged: pending] | [judged: pending] | none |
| (b) CompositionSwapChain | [judged: pending] | [judged: pending] | [judged: pending] | [judged: pending] | none |
| (c) CompositionSwapChain | [judged: pending] | [judged: pending] | [judged: pending] | [judged: pending] | [judged: pending] |
| (a) embedded | [judged: pending] frames over budget (proxy) | [judged: pending] | | | none |
| (b) embedded | [judged: pending] frames over budget (proxy) | [judged: pending] | | | [judged: pending] |

Outside the gate: a step of ten notches per frame (more than the viewport) on each window case shows that (b) and (c) fall back to
a whole repaint and are not worse than (a): [judged: pending].

Decision per the rule above: [judged: pending; the conductor decides from the judged receipt].

### What the dry runs showed about the method (not judged)

The first prototype's dry run (25 November 2026) found every scroll frame building a whole UI Automation snapshot (1,200 builds in
1,200 frames), which dominated the frame. `W8.3` has since made a Grid scroll a declared change of the Grid's own record; the
port's dry run (see the report of 6 December 2026) records `accessibilitySnapshotBuilds` per run so the judged run shows whether
that is still so. Under load, missed frames varied between runs of one case by more than the differences between cases: the
judged run needs the quiet machine its conditions name.

## Findings W4.9 relies on

- Both window-host presentation modes create `DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL` chains with two buffers, so scroll and dirty
  rectangles need no chain change. The DXGI documentation allows scroll rectangles on flip-model chains only, dirty rectangles on
  both models, neither on multisampled chains, and partial presentation not with `FLIP_DISCARD`.
- `pScrollRect` is the destination rectangle; its source is the destination less `pScrollOffset`. Passing the source rectangle
  instead fails with `DXGI_ERROR_INVALID_CALL` on WARP and on the hardware adapter, in both modes.
- A `Present1` with scroll and dirty rectangles is one present: it spends one frame credit of the `W3.6` pacer like any present.
- The runtime copies the scrolled area and the previous frame's other updated areas at `Present1`: consecutive scroll frames, and scroll frames
  after whole frames, stay bit-exact in the presented image (the pixel check above). A region frame of another control right after
  a scroll frame is not exercised by the pixel check.
- An overlapping copy inside one texture is not allowed (`CopySubresourceRegion`: source and destination must be different
  subresources), so the embedded band path needs a scratch texture, whose bytes count as the view's memory.
- An off-screen window at the bottom of the z-order is composed at the display's rate: its frame statistics advance at 120 Hz and a
  stall shows as missed frames, on both adapters and in both modes (first prototype's experiment).

## What the prototypes do not handle

- A translucent overlay across the body's edge, or any control drawn over the scrolled rows (a popup, a tooltip, a drag ghost,
  an inline editor): (b) would copy its pixels with the rows and (c) would hide or bake them. The prototype only recognizes a
  frame whose sole invalidations were the Grid's scroll; an overlay that does not invalidate is not detected.
- Horizontal scrolling, a `Tree`, a `ScrollPanel` or any scroller other than `Grid`'s vertical wheel scroll; keyboard, scrollbar
  drag and touch scrolling (only `Grid::OnMouseWheel` reports a scroll). A scroll by a fraction of a device pixel paints as today.
- More than one scroller changing in the same frame, or two windows of one thread scrolling together, paint as today.
- (c) does not report its surface through the host's statistics or the retained caches registry, keeps no budget (`W9.8`) and is
  rebuilt after every non-scroll frame.
- The embedded band does not account the scratch texture in `EmbeddedStatistics` (the receipt adds it beside the surface).
- Each rectangle is a separate pass over the tree, culled by `W4.10`; headers and the Grid's own preamble run once per pass.
- (c) commits DirectComposition after the swap chain's present; the two may reach the screen one compositor frame apart, which the
  pixel check (read after `DwmFlush`) does not see.

## Reproduce

The judged run, from a clean checkout of `pm/w0-10-scroll-prototype-step3` with nothing else running:

```powershell
./performance-scroll.ps1            # builds x64 Release, then judges
./performance-scroll.ps1 -SkipBuild # uses the x64 Release build already in .build/x64/Release (build it from the same commit)
./performance-scroll.ps1 -DryRun -SkipBuild -Runs 1 -Frames 240 -SkipEmbedded   # the pipeline on the machine as it is; not judged
```

It needs, and checks without changing any: the High performance power scheme already active (`powercfg /getactivescheme`); a
display at 120 Hz; an x64 Release build of a clean tree (no uncommitted change; the receipt names the commit); the hardware
adapter; at least 5 runs of 1,200 frames; the pixel check not skipped. It refuses to publish a judged receipt when a run was not
composed at 120 Hz (statistics missing, another compositor clock, an occluded or failed present, fewer than half the presents
displayed, a software adapter) or the pixel check failed; such a receipt is written as `receipt.not-judged.json` under
`.build/w0-10/`. It never switches the power scheme or a display mode.

Before it builds or measures anything it writes its record of these checks, `run-record.json`, into its raw directory, and every
child's report and the runner's observations of it (`*.host.json`) beside it; the receipt is built from that directory alone.
`./performance-scroll.ps1 -SummarizeFrom <raw directory>` rebuilds a receipt (`receipt.rebuilt.json`) from such a directory without
measuring; it is labelled rebuilt from raw reports and is judged only when the directory holds the record of a judged run and
every report it asked for.

What it shows on the desktop: nothing the person sees or touches. Each case is a fresh `DxUi.ControlTests.exe --no-activate`
process (or `DxUi.EmbeddedTests.exe --timing-method`, which creates no window). The test windows are top-level
`WS_EX_NOACTIVATE` windows shown without activation at (-32000, -32000), off every monitor, at the bottom of the z-order, so they
get no taskbar button; a blocker on the test thread refuses any activation or focus change and the test fails if one is tried. The
pointer is never moved: wheel and move input are sent as window messages. The pixel check holds two windows (reference and
prototype) for about 2 minutes; each timed case holds one window for about 15 s.

Duration after the build: about 12 minutes (25 window runs plus 5 large-step runs of about 15 s, the pixel check about 2
minutes, 10 embedded runs of about 15 s); the script prints its own estimate first.

Reading the receipt: `zeroMissedFramesInEveryRun` gives, per window case, whether every FX9-step run had 0 missed frames;
`cases.<case>-fx9.missedFrames` has the median, minimum, maximum and every run's value. Apply the rule above to `b-hwnd` and
`b-composition` (b), `c-composition` (c) and `a-hwnd`/`a-composition` (a); `uiCpuMsMedian`, `privateBytes`, `videoLocalBytes` and
`layerBytesEstimate` give the cost of the winner. The embedded figures are frames over budget, a proxy, and do not enter the rule.
`judged` must be true and `notJudgedReasons` empty.
