# Performance and motion plan, part 2: what remains of motion, layers and scale, 13 December 2026

Closed on 25 December 2026 with every row ticked, and archived. Created on 13 December 2026, when the developer closed
the [performance and motion plan](PerformanceAndMotion_2026-11-13.md) with what was built: "create a new spec
with the remaining part, remove it from the previous one and move it to done". This plan holds everything that remains
of it. A ticked item is implemented; an unticked item is not. A box marked "in pull request 406 at the time of writing"
is work a worker was doing when this plan was written; it is ticked only when it lands with its tests. On 22 December
2026 the developer moved the compositor section (`W5.9`, `W9.8`, `W5.10`, `W5.11`) to [its own
plan](../WIP/PerformanceAndMotionCompositor_2026-12-22.md) ("Yes, split B"): this plan closes on its sections A and C. The
final proof of the night of 23 to 24 December 2026 was run again on 25 December 2026, after the developer's answers on
what had been decided in their absence and the correction of one older fault; what each item leaves open, and where it
is kept, is in the Implementation record.

- **Owning contracts**: [performance and resources](../../Core/Core_PerformanceAndResources.md),
  [architecture](../../Core/Core_Architecture.md), [controls and layout](../../UI/UI_ControlsAndLayout.md),
  [input and accessibility](../../UI/UI_InputAndAccessibility.md), [design system](../../UI/UI_DesignSystem.md),
  [embedded rendering](../../Rendering/Rendering_EmbeddedD3D11.md),
  [Win32 host](../../Rendering/Rendering_Win32Host.md), [validation](../../Testing/Testing_Validation.md) and
  [documentation](../../Core/Core_Documentation.md).
- **Coordinated plans**: [remaining work](../WIP/RemainingWork_2026-11-04.md) owns D-P1 and D-Q1, as before.
- **Item numbers**: every item keeps the number it had in part 1 (`W5.9`, `W10.3`, ...), because code comments and
  tests name them. An item built in part keeps its number in both plans; here its title ends with "(rest)" and its
  first line says what part 1 delivered.
- **Measurements**: the receipts of this plan are NOT in the repository. Until 22 December 2026 they were committed
  under a folder of this plan in `Measurements` (127 files, 12.1 MB). On that day the developer decided to take them
  out of the branch and of its history (the audit's hygiene point, under "An audit of this branch"). They are kept
  outside git, byte for byte as they were committed, with a manifest of the blobs: under
  `Z:\DxUi.Perf\evidence\PerformanceAndMotionPart2_2026-12-13` (the project's measurement root on that drive, created
  on 22 December 2026 once the developer authorized that exact path, "Yes, create it"; each of the 127 files checked
  there against its committed blob), in the conductor's worktree under `.build/conductor/measurements-archive-20261222`
  (the first copy, which goes with the worktree), and in the local branch `backup/part2-with-measurements-20261222`,
  which holds the history as it was and is never pushed. Below, "receipts archive" followed by a path names a folder or
  a file of that archive. The history of the branch was rewritten for it: every commit this plan names is named by its
  new hash, and the twelve commits that only added receipts no longer exist. A receipt made after that day stays
  outside git too (the developer's decision of the same day, "Yes, keep them out"): the plan records its figures and
  the command that makes it again, and the receipt joins the archive under that measurement root, in a folder of its
  own. Receipts of part 1 stay under `Measurements/PerformanceAndMotion_2026-11-13/`.
  Seen by the conductor on 22 December 2026 at 20:35: the measurement root `Z:\DxUi.Perf` was empty, written last at
  19:55 that day, by nothing the conductor ran (another root at the top of the drive was written at 20:19, and 237 GB
  of the drive were freed between 19:50 and 20:35). Nothing is lost: the first copy in the worktree (129 files with its
  two lists) and the backup branch are whole. Restored on 22 December 2026 at 21:34 on the developer's word ("Yes,
  restore"), from the first copy: the 127 files and the manifest under the same folder of the measurement root, each
  file checked again against its committed blob and its size (127 of 127), and the root's authorization note written
  again with this history. What emptied the root is not known.
- **Budgets, assumptions and fixtures**: `G1`–`G15`, `A1`–`A16` and `FX1`–`FX14` are those of part 1 and keep
  their definitions there. Budgets `G6`, `G7`, `G14` and `G15` get their receipts in this plan.

## What part 1 delivered

Part 1 ticked 69 of its 92 items in full: measurement (`W0`), correctness (`W1`), quick wins (`W2`), the frame clock
and API revision 6 (`W3`), the region fallback after the `W4.0` no-go (`W4.7`, `W4.9`, `W4.10`), the motion core,
animated assignment, render effects, scrolling feel and pointer input (`W5.1`–`W5.3`, `W5.7`, `W5.8`), text, rich
documents, accessibility and memory (`W6`–`W9`) and the borrowed scheduler (`W10.2`). Eight items were built in part
and their rest is here; eight were closed unbuilt or as written; six not started moved here whole; and `W0.10`,
left open in part 1, has its judged run here.

## Decisions that bind the remainder

The developer's decisions, in the developer's words where they have a name; each binds the items named.

- **"Yes, allow 1 level"**: a partly covered layer pixel may differ by 1 level, an opaque or transparent one by none
  (tab drag picture; `W5.9` in the compositor plan).
- **The compositor's own decisions** ("Twice the window", "Not now, internal", "Next frame", the refused states, popup
  material on a layer, the default presentation mode) moved with it to the
  [compositor plan](../WIP/PerformanceAndMotionCompositor_2026-12-22.md).
- **"Opt-in per panel"**: layout transitions (`W5.5`).
- **"Yes, content only"** (a pending row keeps its identity), **"Slow pulse"**, **"Refuse the copy"** and **"Model
  publishes a row"**, and **"Add failed text"** and **"Keep 20 steps"** (13 December 2026: the pulse keeps its 20
  steps a second, decided with its measured cost) (`W10.3`).
- **"Library only"**: the `Grid` gate `G3` counts the library's own allocations (`W10.1`, `W10.3`).
- **"Lifted tab"**, **"Once, at the drop"**, **"Escape only"**, **"Yes, add the keys"** and **"Yes, keep it"** (tab
  drag picture).
- **Measurement**: memory and CPU are measured on the hardware adapter and on WARP (every item).
- **On-screen runs**: an on-screen judged run is never started without the developer's agreement, asked before each
  run (`W0.10`, `W10.1`).
- **"Yes, paint live"** (21 December 2026): a `TabControl` page fade paints the arriving page live at each frame
  (`W5.4`).
- **"Yes, theme field"**, **"Yes, land at once"** and **"Yes, all land"** (21 December 2026): an application
  selects `Reduce` through a field of `ThemePalette`; under `Reduce` a movement with no picture to fade from lands
  at once; in High Contrast every colour fade lands at once (`W5.14`, and every control's fades).
- **"Yes, keep it"** (21 December 2026): the `Grid` keeps its opt-in rows glide, off by default, which asks the
  model for the rows in view at each of its frames (`W5.5`).
- **"Yes, verify and fix"**, then **"fix all that before continuing the plan"** (21 December 2026): the findings
  of two audits, of this branch and of `main`, are verified against the code, and those that hold are corrected on
  this branch, each with its test, BEFORE any other item of this plan is started. The two audits are merged in
  [Red-team audit remediation](RedTeamAuditRemediation_2026-12-21.md), which holds each finding's status.
  Done on 22 December 2026: the corrections are on this branch and proven on the merged tip (that file's last
  section). Left there, each with its reason: the prepared rows (the developer's decision), the `Expander`'s stale
  visibility and the `ComboBox` accent's width at tiny sizes. The measurement files left the branch on 22 December
  2026, and the audits' simplifications went to a high-priority plan of their own the same day (the developer's
  decisions). The plan goes on from there.
- **"Yes, remove them"** and **"Yes, keep them out"** (22 December 2026): the measurement files of this plan left the
  branch and its history, and a receipt made later stays out of git too (see "Measurements" above).
- **"Yes, split B"** (22 December 2026): the compositor section moved to its own plan; this plan closes on its sections
  A and C.
- **"yes later BUT this must not be forgotten"** (22 December 2026): the audits' seven simplifications wait for this
  branch to merge and are logged as the HIGH PRIORITY plan [audit simplifications](../WIP/AuditSimplifications_2026-12-22.md),
  the next to run. That plan is committed on this branch, so that it merges with the code. The developer's words on the
  close: "archive with all this code when it will be merge" (see "Checks owed across items").
- **"Yes, fade"** (22 December 2026): under `Reduce` the checked colours of a `Toggle`, a `Checkbox` and a
  `RadioButton` fade while the knob, the dot and the marks land at once (`W5.14`).
- **"user visible only but ensure you are keeping the remaining in another spec for later"** (23 December 2026, in
  answer to "Which of the plan's remaining test gaps should be closed on this branch?"): the test gaps a user of an
  application could meet are closed on this branch; every other one, with four small pieces of work this plan never
  planned, is logged in the plan [tests and small work deferred from part 2](../WIP/MotionTestGapsFollowUp_2026-12-23.md),
  committed on this branch so that it merges with the code. Each row moved says so in its place.
- **"don't block on question for the following you are on your own until tomorrow 8h30AM"** (23 December 2026,
  evening): what the conductor decided that night without the developer is marked "decided by the conductor while the
  developer was away, to confirm".

## Order of work

Section A closes what part 1 built and needs no new design. Section B, the compositor, moved to
[its own plan](../WIP/PerformanceAndMotionCompositor_2026-12-22.md) on 22 December 2026. Section C holds the items not started
and the tab drag picture. Two items that edit the same source file do not run at the same time.

## A — Close-out of what part 1 built

- [x] **W0.10 Scroll prototype, three ways (rest).**
  - **Part 1**: the three prototypes were built behind a test switch and ported onto the region present path, with
    their measurement script `performance-scroll.ps1`. They are kept unmerged until the judged run, on the branch
    `pm/w0-10-onscreen` (`cbd771a3d`, 8 December 2026), pushed as it is on 13 December 2026. It stands on `main` of
    6 December 2026 with the plan's commits of that week; the judged run compares the three ways inside that one
    build, so it is taken on that branch as it is. No receipt of this item exists.
  - **Why**: scrolling is the most common full-viewport motion, and region invalidation alone does not make it cheaper
    than a full repaint; `Present1`'s scroll rectangle is unused (`W4.9` passes no `pScrollRect`).
  - **Change**: the judged scroll run on screen (the prototype branch's `performance-scroll.ps1`, about 7 minutes, a
    window on the 120 Hz display) on `FX9` at 120 Hz for (a) full repaint, (b) scroll-rectangle band repaint, (c) a
    DirectComposition visual offset over a retained surface. It needs the developer's agreement before each run.
    Then, by the rule below, the scroll rectangle of `W4.9` that waits for it: scrolling an opaque viewport with no
    translucent overlay across its edge passes `DXGI_PRESENT_PARAMETERS::pScrollRect`/`pScrollOffset` and repaints
    only the exposed band and overlays; the embedded equivalent is a copy inside DxUi's own texture during
    preparation.
  - **Gate**: the receipt exists for (a)–(c), with missed frames, UI-thread CPU and resident and video bytes. Decision
    rule: if (b) gives 0 missed frames (`G6`), `W4.9`'s scroll rectangle is built and `W5.9` serves transforms and
    opacity, not scrolling; if only (c) does, `W5.9` adds scroll layers (its slice 7) under the layer cap and the
    scroll rectangle is not built; if (a) already does, neither adds scroll-specific work. With the scroll rectangle,
    `W4.9`'s third gate clause: `FX9` at 120 Hz, 0 missed frames (`G6`).
  - **Needs**: the developer's agreement for each run; a quiet machine with a 120 Hz display. **Size**: M.
  - **Attempt of 23 December 2026, nothing measured**: the developer agreed to one run that evening while away ("Yes,
    run it"). The prototype branch was built as it is in the verification folder (x64 Release, clean tree, its own
    engine pin), the start was held twenty minutes while two other agents built and tested on the machine, and at 20:20
    the script refused by its own rule: input within the last 10 minutes (idle for 0 s). No window was shown and no
    receipt exists. The conductor does not start it again without asking. The receipt of a later run goes under the
    verification folder's `.build` and is copied to the measurement root, not into `Measurements/` (the script's
    default), by the developer's decision of 22 December 2026.
  - **Run of 23 December 2026, 20:45, NOT JUDGED**: the developer, at the machine, answered "go now", and the conductor
    started the run once with `-OnScreenNow` (the script's switch for a person at the machine who agrees to the window:
    it skips the idle rule at the start only). At the start no build and no test ran on the machine (processors 5%
    busy; the conductor's two workers had been asked to hold theirs), High performance was active, the adapter was the
    NVIDIA GeForce RTX 5080 at 120 Hz, and the pixel check passed. The 30 window runs and the 10 embedded runs
    completed (20:45:38 to 20:52:45). The script labelled its receipt "not judged" and gave no verdict: 5 of the 30
    window runs saw keyboard or mouse input during the run, those of sequence 2, 8, 14, 20 and 26, about 64 s apart,
    and the conductor read no input in the four minutes after the run (the idle time only). Whether a person or a
    program gave that input is not established (Mouse Without Borders runs on the machine; its settings were not read).
    Recorded, not a refusal: the processors were 8 to 16% busy over the window runs, the measured program included, and
    what else ran is not attributed. The numbers, as indications only. Missed frames in each of five runs of about
    1,192 refreshes on `FX9`: with `HwndSwapChain`, (a) 2, 1, 2, 0, 0 and (b) 1, 1, 1, 3, 2; with
    `CompositionSwapChain`, (a) 1, 0, 1, 3, 2, (b) 1, 0, 0, 0, 0 and (c) 0, 1, 0, 1, 0. No way gives 0 missed frames in
    every run; with `HwndSwapChain`, which the library keeps, (b) does not miss fewer than (a). The UI thread takes 3.0
    to 3.6 ms a frame (the medians of the cases) in every way; video memory on `FX9` is 16.3 MB in (a) and (b) and 29.9
    MB in (c). The large step, outside the gate, one run each: 0 to 2 missed. No clause of the decision rule is met by
    a judged receipt, so the item stays open and `W4.9`'s scroll rectangle is not built on these numbers. The receipt,
    its 123 raw reports and the run's log are in the measurement root under
    `evidence\PerformanceAndMotionPart2_2026-12-13\W0.10\20261223T194539Z-not-judged\`. A judged run needs no input on
    the machine for its nine minutes; the conductor does not start one again without asking.
  - **Judged run of 23 December 2026, 21:06**: the developer answered "do now" to the question of when to run it again,
    and the conductor started it once more with `-OnScreenNow`, when the machine had been without a build or a test for
    half a minute (processors 0% busy at the start; 5.7 to 8.4% over the window runs, the measured program and the
    compositor included). The script labelled its receipt "judged": no input during any run (the conductor's own watch
    of the idle time saw none from 21:06:39 to 21:13:24), every window run composed, the foreground window unchanged,
    the pixel check passed; NVIDIA GeForce RTX 5080 at 120 Hz, High performance, the prototype commit `cbd771a3d`, x64
    Release, a clean tree. On `FX9` (1280 by 720, a `Grid` of 100,000 rows beside a `Tree` of 10,000), five runs of
    1,200 frames for each way, about 1,192 refreshes a run; the UI thread's time is the median of a frame, with its
    95th percentile in brackets:
    - (a) whole repaint, `HwndSwapChain`: missed 2, 2, 2, 3, 3; UI thread 2.79 ms (3.70); render 0.81 ms; 921,600
      pixels painted a frame; video memory 16.3 MB.
    - (b) band through the scroll rectangle, `HwndSwapChain`: missed 2, 1, 2, 0, 0; UI thread 2.70 ms (3.67); render
      0.66 ms; 79,287 pixels a frame; video memory 16.3 MB.
    - (a) whole repaint, `CompositionSwapChain`: missed 1, 1, 3, 1, 0; UI thread 2.78 ms (3.75); render 0.78 ms.
    - (b) band, `CompositionSwapChain`: missed 0, 0, 1, 0, 0; UI thread 2.65 ms (3.54); render 0.63 ms.
    - (c) layer, `CompositionSwapChain`: missed 3, 1, 0, 1, 0; UI thread 2.88 ms (4.02); render 0.89 ms and present
      0.22 ms (0.04 to 0.07 ms in the other ways); 10,464 pixels a frame; video memory 29.4 MB, of which the layer is
      4.2 MB by estimate.
    - In every way: private bytes 62 to 66 MB, working set 54 to 57 MB. The large step, outside the gate, one run each,
      where (b) and (c) fall back to a whole repaint at every frame: 1 to 5 missed.
    - **What it says**: no way gives 0 missed frames in every run, so no clause of the decision rule is met: not (b),
      not (c) alone, not (a). The scroll rectangle paints 11.6 times fewer pixels and takes 19% off the render time,
      but the UI thread stays between 2.65 and 2.88 ms of the 8.33 ms of a frame in every way, and the missed frames (0
      to 3 of about 1,192, at most 0.25%) do not follow the way: with `HwndSwapChain`, which the library keeps, (b)
      missed fewer than (a) here and more than (a) in the run of 20:45, which is not judged. `G6`'s "0 missed frames"
      is reached by no way on this machine.
    - **Where it stands**: the gate's receipt exists. The rule has no branch for this result. Decided by the conductor
      on the night of 23 December 2026, while the developer was away, to confirm (`D8` of
      `MotionTestGapsFollowUp_2026-12-23.md`): no scroll-specific work is built, neither the scroll rectangle of `W4.9`
      nor scroll layers. `W4.9`'s third gate clause (`G6`, 0 missed frames) is reached by no way on this machine: it is
      recorded as measured, not reached. The item closes on that decision; the prototype stays on its branch
      `pm/w0-10-onscreen`, should the developer decide otherwise.
    - **Answered by the developer on 24 December 2026** ("Build it later", to "Close the scroll item W0.10 with no
      scroll-specific work built?"): the item stays closed here as measured, and the scroll rectangle is built after
      the merge of this branch, under its own plan, [ScrollRectangle_2026-12-24.md](../WIP/ScrollRectangle_2026-12-24.md). The
      scroll layer is not part of that answer.
    - The receipt, its 123 raw reports and the run's log are in the measurement root under
      `evidence\PerformanceAndMotionPart2_2026-12-13\W0.10\20261223T200632Z-judged\`.

- [x] **W5.4 Motion in every control (rest).**
  - **Closed** at the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
    checks owed): every row below is ticked. What the item leaves open, and where it is kept, is in the Implementation
    record at the end of this plan.
  - **Part 1**: slice one ([fragment](https://github.com/RedSalamanders/DxUi/blob/76dfd0b6fe2a54915b5a859657ad56abd69551b5/Changes/2026-12-07-control-motion.md)): the `Button` family, `Slider`,
    `ProgressBar`, `ThroughputGraph`,
    `PageIndicator` (`PageIndicator::SetPageCount` (`src/Controls/DxUi.Controls.cpp:6700`)), `TabControl` selection,
    `Splitter`, `NumericStepper`, `ColorSwatch` and the `ColorPicker` focus ring, with the shared motion probe and the
    frozen-progress captures.
  - **Why**: the state changes users notice most should move through the motion core; the rows below still use their
    own patterns or snap.
  - **Change**: the allocation proof on the window host. Slices two and three: the item does not name them, so these
    are the rows of its catalog that slice one does not cover. Grouping (18 December 2026, read from
    `Tools/MotionCoreAllowList.json`): slice two moves onto the motion core the animations that exist today with a
    pattern of their own, which the allow list names "later slice" (scrollbar hot color, `Tree` expander chevron,
    `Grid` sort glyph, spinner and marquee, the `MenuPopup` slider item, the caret, and the start tick and linear
    progress `PageHost` still holds); slice three gives motion to the rows that snap today (every other row below).
    Slice two, first half (18 December 2026):
    - [x] The `PageHost` page change is held whole by the motion core under `curve.page`. Its pictures already
      came from motion-core values (`W5.6`); what the `PageHost` still held was a private structure: whether a
      transition runs, a start tick and a copy of the linear progress (read by the debug state and by a performance
      value) and the diagnostics seam's frozen progress. They now live with the transition's motions
      (`src/Controls/DxUi.PageTransition.cpp`), and the two allow-list entries are gone. A page change makes one
      start under `curve.page` on the shared motion probe, and one under `spring.spatial` and one under
      `curve.fade` when the connected element flies; under reduced motion one landing and no tick
      (`TestPageChangeIsOneCurvePageMotion`, suite `Embedded`: `G14` at 30, 60, 144 and 240 Hz in 8, 15, 36 and
      60 frames with a largest difference of 0; 0 ticks from the frame after the landing one; seen failing first by
      its author with the probe notes disabled). The test stands beside the catalog rows, not among them: a row
      requires an animated scalar, and the page motion is a raw `MotionValue`. The private structure left the
      public header, so the class's size changes; no public or protected member does. The author's runs: the page
      transition tests in Debug, Release and under the sanitizer, and every non-interactive suite in Debug. On the
      part 2 branch: the page transition tests pass in Release and in Debug (the new test's lines are in both
      logs), the suites `Embedded`, `Control`, `Animation`, `Rendering`, `Accessibility` and `WindowHost` pass
      whole in Debug, and the gallery's `PageHost / Transition` tile is identical to the capture taken before the
      change at 100, 125, 150 and 175% in three themes.
    - [x] The caret is not moved, and stays on its own clock (decided by the conductor, 18 December 2026). The caret
      follows the user's settings through `W3.2`'s state machine: a flip every `GetCaretBlinkTime()` ms from the
      last restart, steady when that time is infinite, in a read-only field and under reduced motion, and steady
      shown after the caret timeout (`SPI_GETCARETTIMEOUT`). `curve.blink` is a fixed 1,060 ms token and can
      express neither. The allow-list entry `kDefaultCaretBlinkTimeMs` is the fallback when `GetCaretBlinkTime`
      fails; its reason now says "not a transition". The row "the caret's `curve.blink`" below is closed by this.
    - [x] The `MenuPopup` slider item (`spring.control`). Its 160 ms ease-out lived on the popup's window and its
      behaviour tests are in the focus-taking suite `Menu` alone
      (`TestMenuGraphicalSliderSupportsClickDragAndAnimation` and two more). Decided by the developer on 19
      December 2026 ("Yes, move it"): the slider item moves on `spring.control`, like the library's other value
      indicators, and the timing change is accepted. Built the same day: the thumb's position is one animated
      value of the motion core under `spring.control`, started on the popup's content control, which ticks it,
      repaints the popup while it moves and asks no tick once it lands exactly on its stop. A stop changed in
      flight keeps the position and the velocity; under reduced motion the thumb lands at once. The drawn position
      is held between the first and the last stop, as `Slider` holds its own, so the thumb and the filled part of
      the track never leave the track. The value and its label change at once, as before. The private duration,
      the private ease-out and three allow-list entries are gone (`kSliderAnimationDurationMs` and the two of
      `SetSliderAnimationTarget`, now `MoveSliderThumb`). No public API changed. The specification and a changelog
      fragment state the visible change.
      - What a user sees, by the author's measurement at 60 Hz: for one stop the thumb reaches the stop at 250 ms
        and rests at 433 ms, where it took 160 ms, and passes the stop by 0.005 of a stop (0.28 DIP); from the
        first to the last of five stops it rests at 483 ms, with 0.02 of a stop (1.1 DIP) held inside the track.
      - Tests, in the suite `Animation` (`Controls.Tests.MenuSliderMotion.h`), through a seam of the diagnostics
        builds that drives the popup's slider with no window and no focus (`Detail::MenuPopupSliderForTest`): one
        start, an exact landing and no tick after it; `G14` at 30, 60, 144 and 240 Hz (14, 27, 65 and 108 frames,
        error 0); a stop changed in flight keeps the velocity; reduced motion; the thumb stays in the track at
        the ends. Their author saw these five fail on the old code; the sixth, 0 allocations over a move, passed
        on the old code too (a guard; it counts in Debug without the sanitizer only). The author's runs: the six
        tests in Debug, in Release and under the sanitizer, the suites `Animation` and `Control` whole in Debug,
        and the gallery at 100% in three themes, 282 tiles of 282 identical (no tile shows a menu slider).
      - Limits: the seam proves that the landing frame is ticked and asks no tick; it does not watch a real paint
        of that frame. The catalog has no row for it: the test stands beside the catalog. A second slider item
        pressed while the first one's thumb still moves puts the first thumb on its value at once, as before the
        change (one motion per popup; read in the code, not tested).
      - [x] The focus-taking suite `Menu`: run by the conductor on 19 December 2026 with the developer's
        agreement, in Debug, under the interactive lease, on this branch (`c83faf076`): it passes whole, 0
        capability skips, the desktop restored. Its author had read the three tests and changed no assertion
        (they ask that the shown position is below its target right after a press, which a spring that has just
        started gives). The conductor's run on this branch, in Debug: the suites `Animation` and `Control` pass
        whole. Not run: the suite `Menu` in Release and with the sanitizer.
      - [x] Paid by the focus-taking runs of the final proof (the night of 23 to 24 December 2026; "The final proof of
        this branch", under the checks owed): the suite `Menu` passes whole in Release, the sanitizer and Debug on
        `d6a03871d`, once two of its tests were corrected for the row highlight's fade; the slider item's behaviour
        tests are among its tests.
    Slice two, second half, started on 19 December 2026: the scrollbar hot color, the `Tree` expander chevron,
    the `Grid` sort glyph, the spinner and the marquee.
    - [x] The `Grid` sort glyph (`spring.micro`), built on 19 December 2026 by two workers and on this branch
      (the first stopped at its budget with the move coded; the second found why one clause failed in Debug,
      below, and finished). The glyph's cross-fade is one progress from 0 to 1 in a motion block the `Grid` holds
      only while it moves, with the two sort states it fades between; each sort change starts it again from 0
      (`Grid::SetSortSpec` (`src/Controls/DxUi.Grid.cpp:2324`)). It was a private linear fade of 140 ms; under
      `spring.micro` (critically damped, never past 1) it lands about 220 ms after the change. Before the first
      paint, with no host, disabled, hidden, under reduced motion, or when neither state sorts, it lands at once
      with no tick (`Grid::OnEnabledChanged` is a new protected override). The in-between glyph colour is one of
      the paint's transition brushes: a keyed brush per frame otherwise, which the worker saw fail the allocation
      clause in Release with the scope taken out. A frame of the motion repaints the whole `Grid`, as the old
      tick did. Catalog row "Grid sort glyph"; three allow-list entries removed; one old test changed
      (`TestGridTickReturnsTrueForSortGlyphTransition`: the control is marked painted first, and its settled
      samples move from 200 and 400 ms to 300 and 500 ms after the change).
      - The worker's runs: the catalog in Debug, Release and with the sanitizer (47 rows, 0 failed); the suites
        `Grid`, `Animation`, `Accessibility` and `Embedded` whole in Debug; the tooling checks.
      - The conductor's runs on this branch (`b1fdf9be9`) the same day: the suites `Grid`, `Animation`,
        `Accessibility` and `Embedded` pass whole in Debug, and `Embedded` and `Grid` whole in Release. The catalog
        reports 47 rows and 0 failed in both; the `Grid` row's allocation clause is checked in Release and
        reported as not checked in Debug (1,540 counted). The format check and the motion core check pass.
      - Cause of the Debug failure, from the second worker's trace of every counted allocation (the conductor
        read the stacks): none is in the glyph's or the motion's code. Every paint of a `Grid` constructs standard
        strings (the cell it borrows for the paint, swapped in and out, and the row style the model returns), and
        the Debug standard library allocates a 16 byte checked-iterator proxy for each; Release allocates
        nothing there. The catalog had no `Grid` row before, so nothing had met it.
      - Decided by the conductor: the `Grid`'s paint is not changed for this. The catalog follows the convention
        the `Grid`'s other allocation checks already use (`Embedded.Tests.PerformanceGridDataPaths.h`: counted in
        builds whose standard library adds no such proxy): a row says that its control's paint constructs
        standard containers, and its allocation clause is then required in those builds only, with a printed
        line elsewhere. Every other row keeps the clause in every configuration. Built so: the row flag
        `paintConstructsStandardContainers`, set on the `Grid` row alone; in Debug and under the sanitizer the
        catalog prints that the clause was not checked and the number counted (1,540 over the row's frames).
      - Deferred to the plan of deferred tests (`T33` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026,
        by the developer's decision ("user visible only"). The runs it names belong to this branch's final proof round.
        Open, not planned: a `Grid` paint that constructs no string per paint (a cell and a row style that are reused),
        which would let the clause hold in Debug too. No user of a Release build sees a difference.
    - [x] The scrollbar hot color of the `Grid` and the `Tree` (track and thumb) moves under `spring.micro`
      through the motion core. Built by a worker on 19 December 2026 and on this branch. Each scrollbar has two
      hot strengths, the track's and the thumb's, one animated field each in its control's motion block (the
      `Tree` gains a block; the `Grid`'s also holds the sort glyph), held only while one moves. The control
      keeps the targets the last change left (8 bytes per scrollbar), which a field at rest shows. A change
      makes one start per strength whose target changes. The strengths land about 220 ms after the change (the
      old transition was linear, one full span per 140 ms, on a clock of its own); the resting colours are
      unchanged, and an in-between colour is drawn through the paint's transition brushes. Under reduced
      motion, before the first paint, without a host, disabled or hidden, a change lands at once.
      - Two rows of the catalog ("Grid scrollbar hot colour" with the row flag above, "Tree scrollbar hot
        colour" without it: the `Tree`'s paint passes the allocation clause in Debug too). Seven entries left
        the allow list. The public structure `ScrollbarAnimationState` stays declared and is no longer used by
        the library; no public or protected member was removed.
      - Two older tests changed with it, `TestGridScrollbarFeedbackFollowsHoverAndDragState` and
        `TestTreeScrollbarFeedbackFollowsHoverAndDragState`: they drove a private clock through `Tick` with
        times of their own and now drive the host's animation clock; each still requires frames while the
        colour moves, a landing, and no tick after it.
      - Not changed, read in the code and not measured: a frame of the colour repaints the whole control, as a
        frame of the old transition did (the scrollbar alone would be enough).
      - The worker's runs: the catalog (49 rows, 0 failed) and the two tests in Debug, in Release and with the
        sanitizer; 19 suites whole in Debug; its new tests seen failing on the library before the change.
      - The conductor's runs on this branch (`8d52a292d`, 19 December 2026): the suites `Grid`, `Tree`,
        `Animation`, `Accessibility` and `Embedded` pass whole in Debug, and `Embedded`, `Animation`, `Grid`
        and `Tree` whole in Release. The catalog reports 49 rows and 0 failed in both; the two `Grid` rows'
        allocation clause is checked in Release and reported as not checked in Debug. The format check and
        the motion core check pass. Not run by the conductor: the sanitizer.
    - [x] The `Tree` expander chevron (`spring.control`), built by a worker on 19 December 2026 and on this
      branch. Up to four chevrons turn at once, each a progress from collapsed to expanded in a slot of the
      `Tree`'s motion block with the item it turns for. A fifth turn within the time a turn lasts (about
      420 ms, the worker's figure) lands the one nearest its landing and takes its slot, so the block never
      grows and a frame allocates nothing; four is the worker's choice. A reversal continues from its value
      and velocity (the old turn, 240 ms on a curve of its own, started again from rest), and the turn passes
      its end by the spring's small overshoot, as the `Button` disclosure does. The chevrons still ask frames
      only while the last paint drew one turning (`W3.4`). Under reduced motion, before the first paint,
      without a host, disabled or hidden, a change lands at once. The `Tree` no longer calls
      `EvaluateEasing`; five entries left the allow list.
      - One row of the catalog ("Tree expander chevron"; its allocation clause passes in Debug too).
      - Three older tests changed with it. `TestTreeChevronTurnsOnRowsNotReady` marks its `Tree` painted (on
        its windowless host the turn landed at once). The `W5.5` check "no tick after the glide settles" now
        counts the ticks after both the glide and the chevron landed: it held only because the old chevron
        ended before the glide, and the spring outlasts it. `TestTreeRowsOutOfViewNeedNoTicksWithAWholeNotch`
        changes a printed threshold only.
      - Not changed, read in the code and not measured: a frame of the turn repaints the whole `Tree`, as a
        frame of the old turn did.
      - The worker's runs: the catalog (50 rows, 148 runs in three themes, 0 failed) and
        `TestTreeChevronTurnsOnRowsNotReady` in Debug, in Release and with the sanitizer; the row seen failing
        on the library before the change; 19 suites whole in Debug.
      - [x] The conductor's runs (`9df66893f`, 20 December 2026): the suites `Tree` and `Animation` whole in
        Debug and in Release and `Accessibility` whole in Debug passed (the window-host catalog: every part 0
        failed). The suite `Embedded` ran in both builds up to the borrowed scheduler's paste test, which
        fails for a reason of its own ("Checks owed across items"); the embedded catalog is before it and
        passed. Not run by the conductor: the sanitizer; what `Embedded` runs after that test.
      - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
        checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and under
        the sanitizer.
    - [x] The `Grid` spinner and marquee are on this branch since 20 December 2026 (`d7aaecf4d`), under
      `curve.loop`: one loop in the `Grid`'s motion block serves the busy header's glyph, the spinner cells and
      the indeterminate marquee cells; it runs while one of them shows and stops when none does, when the
      `Grid` is hidden, disabled or off its host, and under reduced motion. The allow list holds no "later
      slice" entry any more (31 entries, none for a control still to move).
      - What a user sees change: a spinner glyph lasts 125 ms (120 before; 16 steps of the 2,000 ms loop); a
        marquee band crosses its track in 2,000 ms (1,400 before); both start with the loop, not from the
        host's absolute clock. Under reduced motion a marquee shows its band centred (it drew none before) and
        a spinner its first glyph; a disabled `Grid`'s spinner stops (it kept turning).
      - What it costs, the worker's measure over one second with one cell in view, the same in Debug and in
        Release: spinners alone 8 ticks (62 before), 1 every-frame wake (62), 7 repaints (62) and 342,608
        pixels invalidated (3,034,528); a marquee as before (62 ticks, 62 repaints). Each repaint is still the
        whole `Grid`: repainting only the cells that show a spinner needs a record of those cells, open.
      - Two rows of the catalog ("Grid busy header spinner", "Grid indeterminate marquee"; a loop row checks
        one start, the phase against the clock at four rates, at most one tick per step, 0 allocations in
        Release, the stop, and no start under reduced motion) and one new test
        (`TestGridSpinnerAsksOneTickPerStep`), all seen failing on the library before the change. Five older
        tests changed: three ask a deadline or a marquee where they asked a frame of a spinner, two attach
        their `Grid` to a host or step the clock by 125 ms.
      - The worker's runs: the new test and the catalog (154 runs, 0 failed) in Debug, in Release and with the
        sanitizer; the suites `Grid`, `Tree`, `Accessibility` and `Animation` whole in Debug. Not run by it:
        `Test-Changes.ps1`; `Embedded` whole (it stops at the paste test).
      - [x] The conductor's runs (`d7aaecf4d`, 20 December 2026): the suites `Grid`, `Animation`, `Control`,
        `NewControls`, `Accessibility`, `Rendering` and `Tree` whole in Debug and `Grid`, `Animation` and
        `Control` whole in Release passed; the embedded catalog and the paint regions group, each run alone,
        passed in both builds; the format check and the motion core scan pass. The conductor's logs repeat
        the worker's measure (a spinner: 8 ticks, 7 repaints, 342,608 pixels in one second; a marquee: 62
        ticks) and the rows' phase against the clock at the four rates. Not run by the conductor: the
        sanitizer.
      - [x] A text left stale, to correct when the slice ends: the "Durations" entry of `Specs/DesignSystem/README.md`
        still names the tree expander (240 ms), the grid sort glyph and scroll bar hot colour (140 ms) and the menu
        slider item (160 ms) as controls that have not moved onto the tokens, and its list of moved controls names
        neither the `Tree`, the `Grid` nor the `MenuBar`. Corrected by the second texts worker on 23 December 2026
        (below): by the code the glyph and the hot colour of the `Grid` and the `Tree` are on `spring.micro`, the tree
        chevron and the menu slider item on `spring.control`; only a caret's blink is on no token.
      - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
        checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and under
        the sanitizer.
    - `Tree` hover and selection highlight (`spring.micro`; the expander chevron is done, above), reorder drop
      glide (`spring.spatial`).
    - `Grid` hover and selection highlight (`spring.micro`; the sort glyph is done, above), spinner and
      marquee (`curve.loop`, `steps` for the spinner); rows after sort and column resize and reorder drop are `W5.5`.
    - `ComboBox` popup open and close (`spring.spatial` offset and `curve.fade`) and item highlight (`spring.micro`).
    - `MenuPopup` open and close and row highlight (its slider item is done, above); `MenuBar` item highlight.
    - `TooltipLayer` (`TooltipLayer::SetTooltip` (`src/Controls/DxUi.Controls.cpp:14775`)) show and hide (`curve.fade`,
      with the tooltip state machine).
    - [x] Slice three, first group (the input controls): a worker is on the `TextField`'s hover and focus looks
      (frame border and fill, the accent bar; `spring.micro`), then on the `ComboBox` field and the `TagPicker`
      frame, which is drawn from its inner `ComboBox` (launched on 19 December 2026). Read before the launch: the
      `TagPicker`'s tags have no hover, press or selection look today, so the row "hover, press and selection"
      below names looks that do not exist; the worker moves the frame and reports what the row would need. The
      suite `NativeTextInput` takes the focus and is owed for a change of the `TextField` (with the developer's
      agreement).
      - The `TextField` part came back built and not committed (19 December 2026): one progress for the hover
        and one for the focus under `spring.micro`; border and fill move between their two resting looks, the
        accent bar fades by its opacity; in High Contrast the focus look lands at once, as the `Button`'s; the
        control grows by 8 bytes at rest. Two rows of the catalog pass in Debug and in Release (51 rows, 0
        failed; seen failing on the library before the change). Not run by that worker: the sanitizer, the
        suites `Theme`, `Control` and `Embedded`. The `ComboBox` field and the `TagPicker` frame were not
        started.
      - What stopped it: the gate "`FX1` read-only ticks nothing on the window host"
        (`TestFrameScheduleGatesOnWindowFixtures`). The first step of the fixture's read-only phase changes the
        focus, and a focus change now ticks for about 220 ms on the field that loses it and on the one that
        gains it. Decided by the conductor: the gate keeps its meaning and its number (a read-only field at
        rest ticks nothing); the fixture makes the focus change in a step of its own before the phase, as its
        warm phase already does for the editable field; what the focus change costs is stated in the
        specification. Five older tests of the caret clock and of the frame schedule met the same fact and were
        adapted by that worker (two let the look land first, three run in High Contrast).
      - [x] The `TextField` part is on this branch since 20 December 2026 (`d1b0ef6c1`), finished by a second
        worker. The fixture `FX1` plays its focus changes to the read-only and to the multiline field in
        phases of their own (`readonly-focus`, `multiline-focus`), so its idle phases measure a field at rest
        and the gate keeps its number. Two new tests: after a blur whose look still moves the schedule stays
        until the look lands and empties then (`TestFrameScheduleEmbeddedBlurInFlightEmptiesWhenTheLookLands`,
        seen failing with the look made to snap); a field destroyed, detached or hidden while a look moves
        leaves no every-frame request (`TestFrameScheduleEmbeddedTextFieldLooksInFlightAtDestroyDetachAndHide`).
        One change to the built part: the focus look moves toward the focus the field has once its blur
        handler ran.
        - Older tests adapted, none changed in what it proves (the worker's list): two of the caret clock,
          the frame schedule's rebase test and three scenes of the animation request run in High Contrast,
          where the focus look lands at once; the unseen caret cost, the caret flip regions, the partial
          present and the frame pacing tests let the look land before they measure.
        - A later frame of a hover or focus change repaints the field and 3 px around it (206x38 pixels on
          the test's field), not the window. A `NumericStepper`'s field moves the same way; the
          `RichTextEditor`'s frame, which reads the same resolver, still snaps.
        - The worker's runs: the catalog in Debug, in Release and with the sanitizer (the two rows: 8, 15, 33
          and 54 frames at 30, 60, 144 and 240 Hz); every suite but `Embedded` whole in Debug (that one
          stopped at the paste test, which `main` has corrected since); `Rendering` whole and the named
          tests of `Animation` and `WindowHost` in Release.
        - [x] The conductor's runs (`a199d4e30`, 20 December 2026), in Debug: the suites `TextField`, `ReadOnly`,
          `ComboBox`, `NewControls`, `MultilineText`, `Accessibility`, `Animation`, `Control`, `Theme` and `Rendering`
          pass whole. `Embedded` FAILS at `TestTickDirtying`, which the failing paste test had hidden from the worker's
          runs: it focuses a `TextField` with motion on and asks that a tick inside the caret's blink phase repaints
          nothing, and the focus look now moves during its first frames. That is the change, not a fault of it.
          Corrected in the test the same day: it runs in High Contrast, where the focus look lands at once, and asks
          the same of the caret. Not run yet with the correction. In Release, the same round: the suites `TextField`,
          `EditorControls`, `Tree`, `Animation` and `Rendering` pass whole (the catalog: 57 rows in three themes, 169
          runs, 0 failed); `Embedded` stops at the same test. Reconciled on 23 December 2026: the `Embedded` program
          passes with the corrected test (`e25224f22`), as the bullet below says.
        - [x] With the corrected test (`e25224f22`, the conductor's next round the same day): `Embedded`
          passes whole in Debug and in Release.
        - [x] Not done: the suite `NativeTextInput`, which takes the focus (with the developer's
          agreement).
          - [x] Paid by the focus-taking runs of the final proof (the night of 23 to 24 December 2026; "The final proof
            of this branch", under the checks owed): the suite `NativeTextInput` passes in Release, the sanitizer and
            Debug on `a0ef04820`.
      - [x] The `ComboBox` field's hover, open and focus looks move under `spring.micro` for each variant
        (`2105829bd`, 20 December 2026, built by a worker on the `TextField` model): one progress each in a
        block held only while one moves (the control grows by the pointer: 1,168 bytes in Debug, 1,056 in
        Release); the frame alone is mixed (field fill and border, drop button fill and border, split line,
        the Modern focus accent), the text, caret, selection, chevron and popup do not move. The Edit variant
        draws no open look, so its open lands; in High Contrast focus lands and hover and open move. Eight
        catalog rows (71 `Row` lines on the tip), one test of a look in flight at destroy, detach, hide and
        disable. No earlier test was changed: the worker listed the tests that hover, focus or open a
        `ComboBox` and assert at once, and each passed inside its suite.
        - The worker's runs: the catalog in Debug, in Release and with the sanitizer (67 rows on its base,
          199 runs, 0 failed; 24 failed on the library before the change); the suites `ComboBox`,
          `NewControls`, `TextField`, `Theme`, `Control`, `Rendering`, `Accessibility`, `Animation` and
          `Embedded` whole in Debug before its last formatting, `Animation` and `ComboBox` after it;
          `ComboBox`, `Rendering` and `Embedded` whole in Release.
        - Checked by the conductor: the library change, read whole; the worker's kept logs (the three
          catalog logs, the 24 failures and the failing new test on its base); format, documentation, plan
          anchors, motion core, changelog and retained cache registry on the merged tip.
        - [x] A cost, corrected on this branch on 21 December 2026 (`90d1512e7`, built by a worker on 20
          December): while the popup is open, each frame of the open look repainted the WHOLE view
          (76,800 pixels of the test's 320 by 240 view, about 10 frames per opening), because an open
          popup makes the box's painted reach unbounded (`W4.10`) and the motion invalidated the box as a
          whole. A frame of the motion now invalidates the field's rectangle, the popup open or not: one
          rectangle of 33,558 pixels with the popup open, never the whole view (asserted, with a bound of
          37,696); 7,828 pixels for a hover or a focus frame, as before.
          - Not "the field alone" with the popup open: the popup's blurred pane reads the pixels under
            it, the field's lower edge among them, so the region grows to cover the popup. Written in the
            test's bound and in the specification.
          - The test of the frame schedule that held the old figure was seen failing first on the
            worker's base (its kept log).
          - The worker's runs: the suites `ComboBox`, `NewControls`, `Animation`, `Accessibility` and
            `Embedded` whole in Debug, `Rendering` whole in Debug at its second run, and `ComboBox`,
            `Animation` and `Rendering` whole in Release; the catalog in Debug and in Release. Not run by
            it, a reboot having stopped it: `Embedded` in Release and the sanitizer.
          - `TestAttachedComboBoxPopupHoverDoesNotRepaintWhenHoveredItemStaysTheSame` (suite
            `Rendering`) failed once in the worker's first Debug run, while its Release and sanitizer
            builds ran, then passed alone and in the suite run again. Read as the load, not shown.
          - Checked by the conductor: the library change, read whole; the worker's kept logs; the quick
            checks on the merged tip.
          - [x] The conductor's own build and runs (`90d1512e7`, 21 December 2026, the RTX 5080): the suites
            `ComboBox`, `Animation`, `Rendering`, `NewControls`, `Accessibility` and `Embedded` pass whole
            in Debug and in Release (the test that failed once under load for the worker passes in both);
            a later frame of the open motion repaints 33,558 pixels in one rectangle (bound 37,696), of
            the hover and focus motions 7,828. Not run by the conductor: the sanitizer.
        - [x] Two widenings of the catalog for the open rows. The first stays: the first frame after the
          change is left out of the allocation clause (it is the popup's own first paint, which builds its
          surface). The second was a count (the frozen ends could differ from the pictures by up to 4,022
          pixels anywhere) and is now a place (`90d1512e7`): the frozen ends may differ inside the popup's
          rectangle alone, and nowhere else by one pixel. Shown by the worker with a field border made
          wrong on purpose at the frozen end: 334 pixels that the count accepted, and that the rectangle
          refuses in every theme (its two kept logs).
        - [x] The conductor's own build and runs (`3d54cb0fe`, 20 December 2026): the suites `ComboBox`,
          `Animation`, `Rendering` and `Embedded` pass whole in Debug and in Release, `NewControls` in
          Debug. A later frame of the hover or of the focus motion repaints 7,828 pixels in one
          rectangle (the box is 200 by 32); a later frame of the open motion repaints the whole view
          (76,800 pixels), the cost listed above.
        - [x] Not done: the suite `NativeTextInput`, which takes the focus (with the developer's
          agreement); the frozen pictures in the gallery.
          - [x] The picture is made since the night of 23 to 24 December 2026: the gallery tile `ComboBox / Hover (half
            way)` (the worker's six commits and what was read and looked at are recorded with the pictures the
            documentation of part 1 lacked).
          - [x] Paid by the focus-taking runs of the final proof (the night of 23 to 24 December 2026; "The final proof
            of this branch", under the checks owed): the suite `NativeTextInput` passes in Release, the sanitizer and
            Debug on `a0ef04820`.
      - [x] The popup's item highlight (the row under the pointer or reached by the arrow keys) fades from
        row to row under `spring.micro`, as the `Tree`'s row hover, on this branch since 21 December
        2026 (`343ab66e5`), on the default material only. Not started by the worker of the open look,
        whose budget was spent; built by a second worker. Up to four rows fade at once, in the box's
        motion block; beyond four, the fade nearest its landing lands. The highlight lands at once under
        reduced motion, in High Contrast, in rainbow mode, under Mica, MicaAlt and Acrylic, on a list not
        painted yet since it opened, and when the list closes, is scrolled by a drag or changes its
        items. The popup opening and closing with motion is not in it: it needs the host files.
        - The worker stopped, as asked, with the fade written and its tests passing in Debug, on this
          cost (its figures, not the conductor's: a 640x480 view, a list of 24 items, Debug). Today a
          highlight change from one row to the next repaints the whole view once (307,200 pixels). With
          the fade, on the default material (Solid) the change repaints 77,559 pixels, then 15 frames
          at 60 Hz repaint up to 77,559 pixels each (the popup with its shadow's reach, never the whole
          view); under Mica up to 131,200 pixels a frame; under Acrylic the whole view at each of the
          15 frames. A row's rectangle grows to the popup's shadow and backdrop because their extents
          depend on the clip (`W4.9`); the popup's retained surface is not made again.
        - [x] Decided by the conductor on 21 December 2026: the fade is kept on Solid as built, with its
          frames bounded by the popup and its shadow's reach (asserted); under Mica and Acrylic the
          highlight lands at once, as today, under one named condition; no host file is touched. The
          worker finishes on these choices.
        - [x] Built on these choices (the worker's Debug runs on the embedded host; its kept logs read
          by the conductor). From one row to the next the change repaints 77,559 pixels, then 15
          frames at 60 Hz repaint at most 77,559 each, asserted against the popup with its shadow's
          reach (77,810), 1,163,385 in all and no whole frame. The first fade creates one Direct2D
          brush, the in-between colour's; a second fade creates none (asserted). Under Mica, MicaAlt
          and Acrylic a change fades no row, asks no frame and repaints the whole view once, as before
          this work. The condition reads the material the theme names (High Contrast and a theme with
          no backdrop are Solid); a paint whose blur cannot be made shows the Solid look for that
          paint, and the highlight still lands then. A Down key held over 20 rows, one key every other
          frame: at most four rows fade, 52 frames, 20 of them whole (a selection change repaints the
          box, as before). `sizeof(ComboBox)` is 1,168 bytes before and after. No host file; the only
          public additions are two diagnostics accessors for the tests
          (`DebugGetFadingPopupHighlightCount`, `DebugGetPopupHighlightProgress`).
        - [x] The worker's runs, in Debug only: the catalog (77 rows on its base, 223 runs, none
          failed; three new rows: in, out, and High Contrast with no fade); the suites `ComboBox` and
          `Animation` whole on the final code; `NewControls`, `Rendering`, `Accessibility` and
          `Embedded` whole one build before its last two corrections; the tests that assert a
          highlight at once, by name. Checked by the conductor: the library change, read; the figures
          in the kept logs (for Mica and MicaAlt the worker's report gave an earlier build's); the
          quick checks on the merged tip.
        - [x] The conductor's own build and runs (`cc8a3d46a`, 21 December 2026, the RTX 5080): the suites
          `ComboBox`, `NewControls`, `Animation`, `Accessibility`, `Control` and `Embedded` pass in Debug
          and, for the first time for this change, in Release. Same figures in both: a change's paint
          77,559 pixels in one rectangle; 15 frames at 60 Hz of at most 77,559 pixels; a second fade
          creates no Direct2D resource; Down held over 20 rows, at most 4 rows fading, 52 frames, 20
          of them whole; under the three blurred materials no fade and no frame asked.
        - [x] Not done: the sanitizer, which the worker did not run (its budget); the frozen pictures
          in the gallery.
          - [x] The picture is made since the night of 23 to 24 December 2026: the gallery tile `ComboBox / List
            highlight (half way)` (the worker's six commits and what was read and looked at are recorded with the
            pictures the documentation of part 1 lacked).
          - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
            the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
            under the sanitizer.
        - Moved to the plan of older faults (`F11`) on 23 December 2026, by the developer's decision on older faults.
          Open: a change that lands (reduced motion, High Contrast, a blurred material) repaints the whole view, as
          before this work, where a change that fades repaints the popup alone. The worker's narrower repaint for a
          landing made `TestAttachedComboBoxPopupMouseLeaveRestoresKeyboardHighlightedItem` fail (a popup never
          painted; the cause was not found) and was taken back.
        - Landings: one for each row moved under the motion core's rule (reduced motion, hidden,
          disabled, before the first paint), one for the change under the popup's own rule (High
          Contrast, rainbow mode, a blurred material, a list not painted yet), as the catalog asks of
          a row that never starts.
        - [x] Decided by the developer on 21 December 2026 ("Yes, land at once"): under Mica and Acrylic
          the highlight changes at once, with no fade, as built (`ComboBox::HighlightLandsAtOnce`, its
          term `PopupMaterialBlurs`); the fade everywhere, at the cost above, is not taken. The
          conductor's reading: MicaAlt goes with Mica (the built term is true for any popup material
          that blurs what is behind it). Nothing to build.
        - Moved to the compositor plan ("Points handed over from part 2") on 23 December 2026: it needs the popup on a
          surface of its own. Open, not assigned: frames of the size of the two rows (about 11,500 pixels against
          77,559), which need the popup's shadow and backdrop extents not to depend on the clip inside the pane, or the
          popup on a surface of its own (`W5.9`); it would also lift the limit under Mica and Acrylic.
        - [x] Noted: this highlight lands at once in High Contrast (two system colours, no colour in between), where
          the `Tree`'s and the `Grid`'s row hover fade: one more difference for the High Contrast decision of `W5.14`.
          Reconciled on 23 December 2026: no longer a difference: every state colour lands at once in High Contrast
          since `e6656614a`.
      - [x] The `TagPicker` frame: on this branch since 21 December 2026, in five commits by five workers
        (`df4449df6` to `ae3ea818b`), after the `ColorSwatch` correction its last test needed (`240c62633`).
        A first worker wrote it and stopped at its budget: one hover progress of the
        picker's own for the pointer over a tag, the padding or the inner box (a hover that leaves the
        picker is decided at its next tick, so that a move onto the inner box starts nothing; a hover
        change of the inner box alone is noticed at the picker's next paint, one frame late), and the
        focus read from the inner box's own field. Its catalog rows pass in Debug; nothing else was run,
        no test of its own was written, nothing was measured, and it names one wrong landing (a reset
        of the interaction state while the inner box is the hovered control). A second worker reviewed
        that design the same day and also stopped at its budget, with one more commit on its own
        branch, a test file of its own (rest, half way, tag to box, frames, landings, allocations) and
        these results, in Debug only, by its report (not checked yet):
        - The picker cannot hear of its inner box's hover at the change: the host tells the hovered
          control alone and offers a parent nothing. The design stays; the limit is measured: with the
          pointer brought straight onto the box, the frame's motion starts 1 frame after the box's.
        - FAULT of the first commit, corrected by the second: a paint whose requests the host drops (the
          frame verifier's reference paint, a picture of a picker that is no longer on its host) set the
          picker's "to decide at the next tick" mark with no tick coming, and the hover then never
          resolved. The paint now asks only on its own host and outside the verifier. A hidden picker
          kept both marks; a hover leaving a picker that lands waited for a tick a hidden picker never
          gets. Both corrected.
        - Found and corrected by the second worker: with the inner box's list open, each frame of the
          frame's hover repainted the whole view (115,200 pixels on a 480 x 240 view), the frame's
          region meeting the open list. The hover now lands at once while the list is open.
        - Figures, list closed: from a tag to the box and back, 0 starts; a frame of the hover is one
          rectangle of 22,820 pixels for a picker of 320 x 64 (15 frames at 60 Hz), then nothing.
        - Decided by the conductor on the night of 23 December 2026, while the developer was away, to confirm: kept as
          built (`D1` of `MotionTestGapsFollowUp_2026-12-23.md`). Not corrected: at a reset of the interaction state
          with the inner box hovered or focused, the box's own fields move (the `ComboBox` has no landing for a reset)
          and the frame follows. No model and no callback is involved. To decide with the `ComboBox`: land or leave.
        - Answered by the developer on 24 December 2026 ("Land at once"): built in `20cfccf3a`. The look a reset takes
          from a `ComboBox` lands at once, with every other look of that box still in flight, and the picker's frame
          lands with its inner box; the two tests were seen failing first. `D1` of the plan of deferred tests has the
          detail.
        - [x] Its landings test FAILS at one case, in the frame verifier: after a picker is removed from a `StackPanel`
          whose layout transition is on, one row stays on screen in frames whose region does not cover it (472 pixels,
          row 67). The conductor first read it as the panel's picture of a removed child: WRONG. A third worker found
          the cause the same day, with runs kept as logs (the conductor read the code: it is as said): neither the
          panel nor the picker, but the scene's second child, a `ColorSwatch` given no extent. The panel lays it out
          with a height of 0, and `ColorSwatch::Paint` draws its inner swatch at its bounds shrunk by 4 DIP with no
          guard: under 8 DIP the rectangle turns inside out and is drawn up to 4 DIP outside the bounds, one DIP beyond
          the 3 DIP a region frame grants a control. The row is there before the removal; nothing repaints it once the
          swatch glides away. The same scene fails with a `Button` or a `TextField` in place of the picker, passes with
          a swatch of 40 DIP and passes with no swatch (the removed child's picture alone repaints as it must). `main`
          has the same line. Corrected on this branch the same day (`240c62633`; the entry and the measure of the other
          controls are under "Checks owed across items"). The landing case kept its scene. Reconciled on 23 December
          2026: corrected (`240c62633`); the test and the suites pass, as the bullets below say.
        - [x] A fourth worker (runs and figures only, no library change) took what was missing, the same
          day, as one more commit on its own branch (its logs read by the conductor for the failing
          line; the rest by its report): the code is formatted; the pixels at rest are equal to the
          commit before the motion in all 36 pictures (three themes, with and without tags, enabled
          and disabled, at rest, hovered and focused), in Debug and in Release; on that commit the half
          way test fails as it must (the frame is already at its end colour at the frozen half);
          `sizeof(TagPicker)` goes from 632 to 640 in Debug (544 in Release after; Release before not
          run), `sizeof(ComboBox)` stays 1,168; the tests rest, half way, tag to box and frames pass in
          Debug and Release; the catalog passes in both (84 rows, 240 runs, 0 failed); the tooling
          checks pass.
          - The editable inner box's allocations: 2 per repaint in Debug, before the motion as after,
            both the iterator proxy of a `std::vector<D2D_RECT_F>` built in
            `BuildNativeCompositionUnderlineRects` from `ComboBox::Paint`; 0 in Release. So nothing
            to correct in the library; the catalog rows of the picker may be marked as the `Grid`'s are
            (a paint that builds a standard container) and use the editable box an application has.
        - [x] Its run of the landings test, with the `StackPanel` case moved last, FAILED earlier: "on a
          TabControl page that leaves: 39 ticks, scheduled 1" against at most 2 ticks and nothing
          scheduled. A fifth worker measured it the same day (one more commit on its own branch; its
          diff and its final Debug log read by the conductor). Both were wrong:
          - the expectation: the 39 ticks are the `TabControl`'s own page fade (39 with no pointer
            move at all), and the picker's request asked before its page was hidden is held by the
            host as for any hidden control. The case now compares with that baseline;
          - FAULT of the picker, corrected: when its page leaves, the picker is told it is hidden while
            its inner box is still the hovered control (the host takes that hover after), so it kept
            a hovered frame; shown again, its first frames drew that stale hover and moved away from
            it (17 ticks more than the baseline, 1 start). A hidden picker now lands not hovered:
            shown again, 0 starts and 2 ticks more than the baseline (the two held requests served).
          - The reset cases, which had never run: with the picker hovered its hover lands (0 ticks);
            with the inner box hovered or focused the box's own field moves and the frame follows it
            (24 and 25 ticks, the picker asking frames at most one frame longer than the box), with no
            start of the picker's own during the reset call and no callback of the application.
            The cases now assert that, under names that say it.
          - Debug and Release: rest, half way, tag to box and frames pass; the catalog passes (84
            rows, 240 runs, 0 failed); `NewControls` and `ComboBox` pass in Debug.
        - [x] The last landing case (the removal from a `StackPanel`) also failed its own assertion in
          Release: 32 ticks against at most 2. Measured by the fifth worker: the 32 ticks are the
          panel's own glide (32 with no pointer move, 32 with a hover pending on the picker); the
          removed picker and its box are held by the schedule in 0 of 120 frames and start nothing;
          the picture the panel paints of the removed picker asks nothing. The case now compares
          with that baseline. No library change. With the `ColorSwatch` guard the whole landings
          test passes in Debug and Release.
        - Found by the first worker, read in the code by the conductor: the frame has no open look (the
          fill and border of the Edit variant do not depend on the open state), so nothing moves at an
          open or a close.
        - [x] Found by the first worker: the editable inner `ComboBox` allocates at each repaint, on the
          base too. Counted by the fourth worker (above): Debug only, an iterator proxy; nothing to
          correct in the library.
        - Deferred to the plan of deferred tests (`T1` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026,
          by the developer's decision ("user visible only"). Open: the catalog rows of the picker still use a
          selection-only box for that reason; to mark as the `Grid`'s rows are and to run with the editable box an
          application has.
        - [x] To put to the developer: the row "hover, press and selection" of the picker names looks that do not
          exist. A tag has one look and its remove mark none; the design system names no state of a tag. Each would
          need a state (the tag under the pointer, the pressed tag, a selected tag), its colours and a hit test. To
          design, or to close the row as it stands. Decided by the developer on 23 December 2026 ("No, close the row"):
          no such looks are designed; the row closes as it stands, with the picker's frame and its inner box, which
          move and are proven.
        - [x] The conductor's own build and runs (`205e47584`, 21 December 2026): `NewControls`,
          `ComboBox`, `Control`, `Animation`, `Accessibility` and `Embedded` pass whole in Debug and in
          Release. The catalog: 84 rows in three themes (240 runs), 0 failed, in both. A hover frame
          repaints 22,820 pixels in 1 rectangle of a 320 x 64 picker, over 15 frames, and nothing at
          rest; in Debug 29 region frames verified, 0 differ. Removed from a gliding panel: 32 ticks
          with and without a hover pending, the picker and its box start nothing.
        - [x] Not done: the sanitizer; the frozen pictures in the gallery; the window host; the suite
          `NativeTextInput`, which takes the focus (the picker's inner box is an editable field).
          - The window host is deferred to the plan of deferred tests (`T35` of `MotionTestGapsFollowUp_2026-12-23.md`)
            on 23 December 2026, by the developer's decision ("user visible only"). The frozen pictures are made on
            this branch; the sanitizer and `NativeTextInput` are with the final proof round.
          - [x] The picture is made since the night of 23 to 24 December 2026: the gallery tile `TagPicker / Focus
            frame (half way)` (the worker's six commits and what was read and looked at are recorded with the pictures
            the documentation of part 1 lacked).
          - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
            the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
            under the sanitizer. The suite `NativeTextInput` passes in Release, the sanitizer and Debug in that proof's
            focus-taking runs (on `a0ef04820`).
        Checked by the conductor: the first commit's diff and the second's corrections, read; the picker
        fault and its correction; the failing lines and the figures in the kept logs; the quick checks
        on the merged tip. The first commit replaced the unused `ComboBoxMotionAccess::ShownFieldStyle`
        by `ComboBoxMotionAccess::Focus` (the frame reads the inner box's focus progress and nothing
        else of it) and corrected the catalog's comment that said the frame "moves with the ComboBox".
    - [x] Slice three, second group: the tooltip's show and hide (`curve.fade`; the state, the delays and the
      accessibility events keep their instants, only the picture fades) and the `MenuBar` item highlight
      (`spring.micro`). A worker was on both (19 and 20 December 2026). The popups are not in it.
      - [x] The tooltip's fade is on this branch since 20 December 2026 (`c90e79297`), built by a second
        worker with the host files, on the conductor's choices below. The host's own layer fades its picture
        in at a show and out at a hide under `curve.fade` (140 ms) on the window host and on the embedded
        host; the state, the delays, hit testing and UI Automation change at once as before.
        - A hide keeps the picture (its text and its layout, moved and not copied) in a block held only
          while the fade moves. A hide during a fade in, or a show during a fade out, goes on from the
          opacity shown; a new text or a new place while shown is drawn at once, with no cross-fade.
        - Lands at once: the end of an inspection (Escape, F1, a press outside), a DPI change, a host seen
          hidden, a detach, a window host that presents no frame, reduced motion. A theme change does not
          land it. It fades in High Contrast too.
        - At rest: 0 ticks, 0 wakes, 16 bytes more in the layer, so in each host. A fade frame repaints the
          tooltip's rectangle as a region: at 60 Hz, 1 rectangle of 2,688 pixels of a 12,000 pixel view, 0
          pixels changed outside it, 0 allocations (embedded host). Frames per fade on the embedded host:
          6, 10, 22 and 35 at 30, 60, 144 and 240 Hz, the opacity equal to the token at each. On the window
          host in real time a fade takes 17 fade ticks and 18 renders on paced frames, with 0 timer wakes.
          The fade's ticks are counted apart (`frame.tooltipFadeTicks`).
        - No catalog row: the catalog drives a control of the tree, and the host's layer is not one. Two
          tests carry its clauses instead (`TestTooltipFadeOnTheEmbeddedHost`, in the embedded catalog
          group, and `TestTooltipFadeOnTheWindowHost`, suite `Tooltip`), each seen failing with the fade made
          to snap.
        - Older tests changed: the tooltip tests that read the schedule right after a show or a hide let the
          fade land first. One count was widened, in
          `TestTooltipFollowsItsTargetBetweenDeadlinesInRealTime`: one timer wake, or none when a frame of
          the fade resolved the target (the case of a shown tooltip whose target is hidden through an
          ancestor: 1 before, 0 after). Accepted by the conductor: the test still asks for one target
          validation and no deadline tick. The gates that count what a tooltip costs (`G1`, the `FX14`
          gates, the wake gates) are unchanged and pass with the same figures in the worker's runs.
        - The worker's runs, all on WARP: the suites `Tooltip`, `Animation`, `Accessibility`, `Control` and
          `Rendering` whole in Debug; the `WindowHost` tooltip, frame pacing and partial present tests by
          name in Debug; the embedded groups in Debug and in Release; the tooltip, frame schedule and
          `FX14` tests by name in Release; the suite `Tooltip` whole and the embedded catalog group with
          the sanitizer.
        - Checked by the conductor: the library change, read whole; the worker's kept logs (the two
          failing-first runs, the figures above, the suite results); format, documentation, plan anchors,
          motion core, changelog and retained cache registry on the merged tip.
        - [x] A limit, read and not run: an embedded view that is hidden when its tooltip changes starts a fade, asks
          for nothing while hidden (a hidden view asks for no frame) and goes on with it when the view is shown again,
          where a window host lands it at the change (the test "presents no frame" leaves the embedded host out). To
          correct: the fade lands at the change on a hidden view. Corrected on 23 December 2026 (`ddc2900ce`, its texts
          `4eaa40e8c`): `HostPresentsNoFrame` answers for an embedded view with the flag the page change already reads
          (hidden, or of no size), so a tooltip that shows, takes new text or hides there lands at that change. The
          worker's test `TestTooltipFadeLandsOnAViewNotShown`, in the control motion group, fails by name on the code
          before and passes after: a hidden view under full motion, `Reduce`, `Remove` and High Contrast, and a view of
          no size under full motion. The limit as written above was short on one point: under `Reduce` and in High
          Contrast the fade did not land either; only `Remove` did. The one accessibility reader of the predicate keeps
          its answer for an embedded view. An independent review by reading (nothing built or run) found no fault in
          the code: by its reading the predicate's other readers (the dispatcher subscription, the scheduled wake) are
          not reached for an embedded host and no UI Automation publication changes. It found two texts inaccurate,
          which the conductor verified in the code and corrected: the new source comment, and the specification's
          sentence, which now says that a hide only waiting for its delay runs once the view is shown and fades then.
          In the conductor's run on `4eaa40e8c`, in Debug: `Tooltip`, `Accessibility`, `EditorControls` and `Tree`
          pass, the control motion (86 rows in three themes, 246 runs, 0 failed), unseen motion and animation request
          groups exit 0, and the quick checks pass.
          - [x] Found by the worker and by the review, new with the tooltip's fade: a fade already MOVING when an
            embedded view loses its size is not landed (`EmbeddedHost::Prepare` with no size does not make the call
            that `SetVisible(false)` makes) and goes on at the next `Prepare` with a size; a tooltip still waiting to
            show survives there too, as on `main`. Corrected on 23 December 2026 (`888d14717`, its texts `d04ef4ba9`):
            at the change to no size, after `OnHidden` and its check, `EmbeddedHost::Prepare` lands a fade in flight
            and tells the schedule. The tooltip still waiting to show is KEPT: a view of no size is paused, and a test
            that `main` has too requires that show to survive the pause (`Embedded.Tests.AnimationRequest.h`), so
            nothing older changes. The worker's test `TestTooltipFadeLandsWhenAViewLosesItsSize` (a show, a hide, a
            hide with another tooltip waiting) fails by name on the code before, with the call removed, and with the
            schedule notice alone removed (a later deadline then does not wake an application that did not read its
            request). Not shown: that the call is made once and not at every preparation of no size (landing twice
            changes nothing). The conductor read the whole change (7 lines of product code) in place of a second
            review; its run on `d04ef4ba9`, in Debug: `Tooltip` passes, the control motion, unseen motion and animation
            request groups exit 0, the quick checks pass.
          - Not shown able to fail, from the review: the test attaches no accessibility, so the guard on the
            accessibility reader could be removed with the test passing (by the review's reading that reader is not
            reached for a hidden view); and the test did not require the single landing of each change (asked of the
            worker above). The single landing is required since `888d14717`: one for the show and one for the hide,
            none for new text, which moves nothing. The accessibility guard is deferred to the plan of deferred tests
            (`T36` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026, by the developer's decision ("user
            visible only").
        - [x] The conductor's own build and runs (`3d54cb0fe`, 20 December 2026): the suites `Tooltip`,
          `Animation`, `Rendering` and `Embedded` pass whole in Debug and in Release. In Release the
          third frame of a fade at 60 Hz repaints the tooltip's 2,688 pixels of 12,000 in one rectangle
          on the embedded host, and on the window host presents those 2,688 pixels alone; the fade takes
          9 frames at 60 Hz there.
        - Deferred to the plan of deferred tests (`T2` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026,
          by the developer's decision ("user visible only"). Not done: the allocations of a fade frame on the window
          host (its test program counts none); the hardware adapter; the suite `WindowHost` whole with the change; a
          picture at a frozen progress in the gallery.
        - A layer an application places in a control tree does not fade (a limit, written in the
          specification).
      - The first worker's finding, kept for the record: the fade cannot be made in the tooltip's own code.
        Read by that worker: a host paints its tooltip
        layer only while it has a tooltip and ticks it only when the show or hide deadline is due, and a
        frame that layer asks for is dropped, since it has no host of its own; a fade out must go on painting
        after the hide, when the layer already answers hidden; a layer placed in a control tree is hidden at
        once by the hide (a hidden child is neither painted nor ticked), and delaying that would move the
        instants of hit testing, layout and UI Automation; such a layer's paint extent has no bound while it
        holds a text, so each frame of a fade would repaint the whole view. What a fade needs: the two hosts
        paint their layer while its picture shows and tick it while it moves
        (`src/Controls/DxUi.WindowHost.cpp`, `src/Rendering/Embedded.cpp`), and a layer in a tree repaints
        its rectangle as a region. A next worker took it with those files, once the `TextField` work was on this
        branch (both change the frame schedule's tests). The conductor's choices for it: the fade is for the
        host's own layer, which draws every tooltip of the library; a layer an application places in a control
        tree keeps showing and hiding at once, stated as a limit; a new text while one shows replaces it with no
        cross-fade; the fade's ticks are counted apart from the deadline ticks; a gate that counts what a tooltip
        costs is not changed by the worker.
      - [x] The `MenuBar` item highlight is on this branch since 20 December 2026 (`a8d7eccc6`). The
        highlighted item is the one it was (the pressed one, else the selected one, else the hovered one); its
        look fades in on the item it reaches and out of the item it leaves, and its tint moves between the
        header's hover and pressed fills, under `spring.micro`; the text colour does not move. Three
        progresses serve the whole bar in a block held only while one moves: a highlight that leaves an item
        while another still fades out replaces that one, so at most two items are drawn in between (by
        construction; no test sweeps the bar). The bar keeps 16 bytes more at rest (computed from its
        members, not measured). Rows "MenuBar item hover", "MenuBar item press" and "MenuBar open item".
        The worker's runs, on its base: the catalog in Debug, in Release and with the sanitizer (52 rows, 154
        runs, 0 failed; the three rows seen failing with the highlight made to snap), and the suites
        `Animation`, `Accessibility`, `Control`, `NewControls`, `EditorControls` and `Rendering` whole in
        Debug. It did not commit, because the suite `Embedded` failed in `TestRoundTrips`: that test fails on
        this branch without the change (see "Checks owed across items"). The conductor read the change,
        committed it and renamed its fragment for what it holds.
        - [x] The conductor's runs (`d7aaecf4d`, 20 December 2026), the same round as the `Grid` spinner's:
          the suites above whole, the window-host catalog among them, in Debug and in Release; the embedded
          catalog in both builds.
        - [x] Not done: the sanitizer; the suite `Menu`, which takes the focus and is owed for the `MenuBar`
          (with the developer's agreement).
          - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
            the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
            under the sanitizer. In that proof's focus-taking runs the suite `Menu` passes whole in Release, the
            sanitizer and Debug on `d6a03871d`, once two of its tests were corrected for the row highlight's fade.
      - [x] The menu popup's row highlight is on this branch since 21 December 2026 (`bbcca9967`,
        `1fe4c8bb0`), by two workers; its focus-taking suites are owed (below). A first worker wrote the
        fade and stopped past its budget, with the code committed on its own branch: four slots with
        their item in a block the popup holds only while a row moves, started where the popup is asked
        to repaint after a change, ticked by the popup's content control, each fade frame adding its
        moving rows alone to the frame's region; the change's own repaint stays the whole popup; it
        lands at once under reduced motion, in High Contrast, in rainbow mode, at a scroll and when the
        rows are built again. It ran the embedded catalog in Debug and nothing else.
        - [x] FAULT in that work, found by the conductor in the worker's own log (21 December 2026): the
          catalog ends with 4 runs failed, which the worker could not name and whose lines it read as
          passes. They are its two rows in Light and Dark, failing the clause "0 allocations over the
          row's frames": the fade's frames allocate, in Debug at least. The cause is not known (the
          popup's paint decodes and parses each row's text; whether a fade frame does so for its rows
          alone or for every row in view is not known either).
        - [x] Finished by a second worker the same day (its logs read by the conductor, its change read).
          - The cause: the popup's paint built a string for each row's label, and every fade frame
            painted all 11 rows (the content control did not declare where it paints, so no row was
            skipped). Before, in Release: 11 allocations and 11 rows per frame, 154 allocations over
            the 14 frames of one change at 60 Hz. Now a label with no `&` is read in place and a marked
            one is decoded on the stack; the content control declares its painted extent; a row that
            misses the frame's region is not decoded, styled or drawn.
          - After, the same in Debug, Release and under the sanitizer: a whole repaint 0 allocations
            and 11 rows; a fade's 14 frames at 60 Hz 28 rows in all (at most 2 a frame, 11,160 pixels a
            frame at 100%) and 0 allocations; 27 frames at 120 Hz 54 rows. The catalog: 82 rows, 238
            runs, 0 failed (4 failed before). The block is 168 bytes, held only while a row moves.
          - A held Down key in Release (a step each 33 ms, 60 Hz, 11 rows shown): over 40 rows 25
            frames and 266 rows a second with the fade against 19 and 248 landing at once, 0
            allocations either way (314 a second before); over 4,096 rows 35 frames and 403 rows
            against 30 and 385. At most four rows fade. In Debug 4 allocations a second remain, in the
            text layout cache at the scroll steps' whole repaints, none in a fade frame.
          - The design points: the paint writes no state any more (the rows shown are noted when the
            popup is laid out and at each change); the popup and its content control each clear the
            other's pointer when they go (two tests under the sanitizer: the root's children cleared
            and the view detached in the middle of a fade); the content control is `final` again; a
            content disabled in the middle of a fade lands its rows (found by the catalog). The first
            worker's three tests failed on its code and pass now, with four new ones.
          - The worker's suites: `Animation`, `Accessibility`, `Control`, `NewControls`,
            `EditorControls`, `Rendering` and `Embedded` in Debug; `Animation`, `Rendering` and
            `Embedded` in Release.
          - [x] Not done: the conductor's own build and runs (the next round). The change reaches the
            real popup window too (it now paints region frames and skips rows), which only the
            focus-taking suites below run.
            - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch",
              under the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in
              Release and under the sanitizer.
        - [x] Owed, the conductor's, with the developer's agreement (they take the focus): the suites
          `Menu`, `MenuResources`, `MenuResourceScaling` and `MenuTextLayoutResources`. The first worker
          names two places of `Menu` a fade may reach: the key-step test that asserts one popup paint,
          no deferred paint and no present without credit in each step's pump, and `FX4`'s 100 keyboard
          steps with its determinism test. The second worker answers from the code whether each passes.
          - Its answer, read and not run: the key-step test should pass (the fade's frame message
            comes after the step's pump and is dropped as stale at the next step), with a race left
            (a frame that retires before the pump's last look). `TestPerformanceFixtureFx4IsDeterministic`
            is at risk: the stale frame message can land in the next step's pump or not, so
            `frame.pacerStaleFrames` can differ between two runs, and the test compares every counter.
            If it fails, to choose after the run: the fade lands while the keys step faster than it
            settles, or `FX4` runs with the highlight landing at once, or that counter leaves the
            comparison.
          - [x] Paid by the focus-taking runs of the final proof (the night of 23 to 24 December 2026; "The final proof
            of this branch", under the checks owed): the suite `Menu` passes whole in Release, the sanitizer and Debug
            on `d6a03871d`, once two of its tests were corrected for the row highlight's fade; `MenuResources`,
            `MenuResourceScaling` and `MenuTextLayoutResources` pass in Debug on `a0ef04820`. The runs found two faults
            of this branch, both in tests and not in the library, both from the row highlight's fade; the conductor
            corrected both, in one test file. First (`ccb5cec1d`): `TestMenuPopupAcrylicLightVisualBaseline` failed in
            the three configurations on `a0ef04820` (21% of the pixels, at most 32 levels). The test hovers the first
            row, parks the pointer and captured as soon as the popup's state said "not hovered": the row was still
            fading out in the capture (seen by the conductor in the picture). The helper that prepares an unhovered
            capture now waits until the popup has painted nothing for 300 ms. The suite stops at its first failure, so
            its 18 last tests had not run before. Second (`d6a03871d`):
            `TestContextMenuPopupFrameCreditSeamRendersEachKeyStepAtOnce` asserts one paint in each key step's pump. It
            passed three times on `a0ef04820`, then on `ccb5cec1d` it failed in Release and in Debug ("2 paints, 0
            deferred" at the first step: the fade's first frame painted within the pump) and passed under the
            sanitizer: the race the second worker had named. The test now runs with a theme that removes motion, as the
            `FX4` fixture's theme does; for that reason `TestPerformanceFixtureFx4IsDeterministic` was not at risk, and
            it passes. What a key step paints while the highlight fades is asserted nowhere now: `T44` of the plan of
            deferred tests. Seen on the way, not changed: a menu row's highlight fades under Acrylic, where a
            `ComboBox` list's lands at once (the developer's decision of 21 December 2026 named the `ComboBox` list).
        - Not built: the popup's open and close with motion. The first worker's reading: a fade of the
          content alone is possible without the compositor (the first frame drawn at progress 0, the
          shadow under the same opacity); a fade of the window itself needs W5.9; a close must not wait
          (the window is destroyed and the command sent at once), so a closing fade needs a surface
          that outlives the popup; the input and UI Automation never wait.
    - [x] Slice three, third group, the `Tree` row hover. Its first point is on this branch since 20 December
      2026 (`00020fefc`): a change of the hovered row repaints the row that lost the hover and the row that
      gained it, each as `Paint` clips it, and nothing else (it repainted the whole `Tree`). A scrollbar hot
      part or a tooltip change keeps its whole repaint; during an expansion's glide the whole `Tree`
      repaints, the rows being drawn away from their places. The repaint is declared to UI Automation as
      the pulse step's is: the hovered row is not part of the `Tree`'s accessibility record.
      - The worker's measure, 36 rows in view at 1280x720 on WARP: one hover change between rows repaints
        50,400 pixels (921,600 before), onto or off one row 25,200.
      - One test (`TestTreeHoverRepaintsItsRows`: no more pixels than the rows concerned and a picture equal
        to a fresh whole paint, in Light and in Dark, with a row half out of view too), seen failing on the
        library before the change. No older test changed.
      - The worker's runs: the test in Debug, in Release and with the sanitizer; every suite but `Embedded`
        whole in Debug (`Embedded` stops at the paste test; its groups `--test-paint-regions` and
        `--test-caret-flip-regions`, run alone, passed).
      - [x] The conductor's runs (`a199d4e30`, 20 December 2026): the suite `Tree` whole in Debug and in
        Release; the test itself ran inside the suite `Embedded` in both builds, before the test that stops
        it, and its lines read in both logs: 50,400 pixels for a change from one row to another, 25,200 to
        or from no row, 37,800 with a row half out of view, in the light and the dark theme; 921,600 (the
        whole view) when the pointer enters or leaves the `Tree`, the point left open below.
      - Moved to the plan of older faults (`F10`) on 23 December 2026, by the developer's decision on older faults.
        Open, found by the worker: when the pointer enters or leaves the `Tree` as a control, the host's own hover
        change (`PaintExtentAccess::AddHoverChange`) still repaints the whole `Tree`. Removing it is a change of the
        host, for every control, not of the `Tree`.
      - [x] The second point, built by a second worker and on this branch since 20 December 2026
        (`36652b809`): the hover fill of the row left fades out and that of the row entered fades in under
        `spring.micro` (about 220 ms), each in one of four slots of the motion block with its item, as the
        chevrons are. Read whole by the conductor.
        - Only the fill moves: the text, the icon, the badge, the chevron and the focus ring keep their
          resting look. A selected row shows its selection; a fade under it goes on unseen and asks for no
          frame. In rainbow mode outside High Contrast, where the text follows the hover, the hover lands
          at once; so it does under reduced motion, before the first paint, disabled, hidden, without a
          host and while the host resets its interaction state (no row is read then).
        - A row entered again continues from the fill it shows. A fifth fading row lands the one nearest
          its end first, so the block never grows. `NotifyDataChanged` lands the fill fading in (the
          hovered row is kept by its index); the fills fading out go on with their items wherever the
          next paint finds them. `SetModel` lands them all.
        - New for an application: to know which item the row left shows, the `Tree` reads that one row
          from the model at a hover change, unless its fill is still fading in. A row that is not ready,
          or whose read fails, shows its new state at once.
        - Cost, 36 rows at 1280x720 on WARP: one hover change between two rows was 1 frame of 50,400
          pixels and is now 16 frames of 50,400 pixels over 250 ms (806,400 in all), no whole frame. A
          fading row is painted, and read from the model, at each of those frames. The `Tree` is not
          larger at rest; the motion block is allocated once at the first move after rest.
        - Tests: the rows "Tree row hover in" and "Tree row hover out" (8, 15 frames at 30, 60 Hz; 63
          rows in the catalog now); `TestTreeHoverFadeCrossesRowsInSlots` and
          `TestTreeHoverFadeUnderSelectionScrollAndModelChange`; `TestTreeHoverRepaintsItsRows` now runs
          with motion on and asks of every fade frame what it asked of the first (the rows alone, equal
          to a fresh paint). Each seen failing on the library before the change (the logs read by the
          conductor). Changed besides: a counting test model can now insert rows above.
        - A wording the worker set and the conductor accepts: the frames of a crossing allocate nothing
          in every build; the pointer moves themselves allocate at most once (the block) in Release and
          are not counted in Debug or with the sanitizer (checked-iterator proxies of the move's own
          containers).
        - The worker's runs: the embedded groups of the `Tree`, the paint regions, the catalog, the crisp
          geometry and others in Debug and in Release, three of them with the sanitizer and under load;
          19 suites whole in Debug (`Embedded` and `WindowHost` stopped at the two failures known that
          day, corrected since).
        - Read in the code and not tested: High Contrast (the fill fades there as elsewhere: it is a
          hover look, not the focus ring), rainbow mode, an expansion or a reorder during a fade.
        - [x] The conductor's runs on this branch (`9dec43e5a`, 20 December 2026): the suites `Tree`,
          `Animation`, `Rendering` and `WindowHost` pass whole in Debug, `Tree` and `Animation` whole in
          Release; the embedded control motion, paint region and cut region groups pass in both builds,
          with the two hover rows at 15 frames at 60 Hz and the fade test under a selection, a scroll and
          a model change. `Embedded` passes whole in Debug with this change in (`b1bfedded`, the round of
          the Alt keys). In Release that run stopped at its first test, which is not of this change (see
          "Checks owed across items"): owed again.
        - [x] Not done: the frozen pictures in the gallery.
          - [x] The picture is made since the night of 23 to 24 December 2026: the gallery tile `Tree / Row hover (half
            way)` (the worker's six commits and what was read and looked at are recorded with the pictures the
            documentation of part 1 lacked).
      - [x] The `Tree`'s selection highlight is on this branch since 20 December 2026 (`624b7ba33`, and
        `3d54cb0fe` for the setup of an older test), built by a worker. Every colour the selection changes
        moves together under `spring.micro`: the fill, the text, the icon, the expander, the badge and the
        focus colour, and on a placeholder row the failed text and the pill. The fade starts from the
        row's unselected look, with its hover fill where one stands. Four slots in the `Tree`'s motion
        block, which is released at rest: no byte more at rest. The selection events of UI Automation stay
        at the change.
        - Lands at once: a change of more than four rows, High Contrast, reduced motion, rainbow mode, a
          model change, a switch between single and multiple selection. The `MenuBar` moves its selection
          look in High Contrast and the `Tree` does not: the two differ, to settle with `W5.14`.
        - The worker's figures, 36 rows in view at 1280x720: the first frame repaints the whole `Tree`
          (921,600 pixels, as before the change), then 15 frames at 60 Hz repaint the changed rows alone,
          25,200 pixels a row. Under a held arrow key over eight rows at most four looks move at once and
          the frames allocate nothing.
        - Rows "Tree selection in" and "Tree selection out" (73 `Row` lines on the tip); in High Contrast
          the catalog expects no start for them, as for a focus change (the shared rule of the catalog was
          edited for it). Three tests in the paint region group.
        - Older tests changed, their assertions kept: `TestTreeIdIndexBytesPerVisibleRow` runs under
          reduced motion (its key press started a fade whose block, under the stopped clock, was counted:
          120,718 bytes against a limit of 120,256; 120,094 in Debug and 120,078 in Release now);
          `TestTreeHoverFadeUnderSelectionScrollAndModelChange` settles after it clears the selection.
        - The worker's runs: the catalog and the cut region group in Debug, in Release and with the
          sanitizer (63 rows on its base, 187 runs, 0 failed; the two rows failed 6 times before the
          change); the suites `Tree`, `Accessibility`, `Animation`, `Control`, `Rendering`, `Tooltip`,
          `EditorControls` and `WindowHost` whole in Debug, and `Embedded` whole in Debug after the
          correction of the older test.
        - Checked by the conductor: the library change, read whole; the worker's kept logs; format,
          documentation, plan anchors, motion core, changelog and retained cache registry on the merged
          tip.
        - [x] A cost, read by the conductor and confirmed by the worker: with multiple selection on,
          every selection change copied the whole selection (two allocations and every selected id) and
          then walked the selection before and the selection after with a lookup for each id, without
          stopping at the fifth changed row. Corrected on 20 December 2026 by a second worker
          (`6728f78c4`): a change is compared over the rows in view, with no copy and no allocation for
          the fade.
          - What is compared: with a single selection, the row that left and the row that joined. With a
            multiple selection, a record on the stack of the change (about 1.2 KB, no member more in the
            `Tree`, no byte more at rest) of the rows the paint visits and one more on each side, each
            with its item and whether it was selected; after the change, the recorded rows in view at
            the new scroll position are compared, up to the fifth that changed (then every look lands).
          - What follows for the user: the count of four is of the rows in view; a click that replaces a
            selection lying out of view fades the clicked row in (it landed before); an arrow key at the
            edge of the view moves the look of the row that leaves and of the row it brings in; a row
            brought in by a larger jump takes its look at once; select all lands every look at once; with
            multiple selection, a view of more than about 125 rows lands every change at once (the
            record's size, from the view's height and never from the size of the selection). All of it
            is in the specification.
          - The figures, in Debug, from the worker's kept logs (the test seen failing first): a Ctrl+click
            that removes one row in view from about 100,000 selected made 61 allocations of 5,063,474
            bytes, 4 of them the fade's; it makes 57 of 3,463,332 bytes, none the fade's, and one look
            moves. Shift+Down adding one row: 24 allocations of 4,000,540 bytes before, 20 of 2,400,414
            after, none the fade's. In Release after the change: 13 and 4 allocations, none the fade's (a
            weaker proof there: the count goes by the call stack, which the optimiser may fold).
          - The worker's runs: the cut region, control motion, data path and paint region groups in
            Debug, in Release and with the sanitizer; the suite `Tree` whole in Debug and in Release;
            `Embedded` whole in Debug. One older test changed, its assertion kept (a set of three rows is
            made with the three rows in view).
          - Checked by the conductor: the library change, read whole; the worker's kept logs; the quick
            checks on the merged tip.
          - Moved to the plan of older faults (`F12`) on 23 December 2026, by the developer's decision on older faults.
            The brief was wrong on one point, and the rest of the cost is older than the fade: the toggle itself
            allocates. A pointer's Ctrl+click on a `Tree` with multiple selection collects every visible row's id and
            copies the selection several times: the 57 allocations of about 3.46 MB above (13 in Release) for 100,000
            selected rows. Not corrected; not assigned.
          - Decided by the conductor on the night of 23 December 2026, while the developer was away, to confirm: kept
            as built (`D2` of `MotionTestGapsFollowUp_2026-12-23.md`). With a multiple selection, a change whose ids
            are not already collected (a plain click, the setter of one item, a removal through UI Automation) reads
            the rows around the view from the model once more, before the repaint reads them. Bounded by the view; a
            model that does not assign into its strings in place allocates during those reads. Not measured on a real
            model.
          - [x] The conductor's own build and runs (`90d1512e7`, 21 December 2026, the RTX 5080): the suites `Tree`,
            `Animation`, `Rendering`, `Accessibility` and `Embedded` pass whole in Debug and in Release.
        - [x] The conductor's own build and runs of the fade as first built (`3d54cb0fe`, 20 December
          2026): the suites `Tree`, `Animation`, `Rendering` and `Embedded` pass whole in Debug and in
          Release; the catalog counts 71 rows in three themes there (211 runs, none failed); under a
          held arrow key at most four looks move and the frames allocate nothing in Release.
        - [x] Not done: the frozen pictures in the gallery.
          - [x] The picture is made since the night of 23 to 24 December 2026: the gallery tile `Tree / Selection (half
            way)` (the worker's six commits and what was read and looked at are recorded with the pictures the
            documentation of part 1 lacked).
      - [x] The `Tree`'s reorder drop glide is on this branch since 21 December 2026 (`2b18e9b14`), built
        by a worker; two faults found in it are corrected (`1d4da35f3`, below). Before it a reorder showed
        a marker and the row never followed the pointer; the drop calls the delegate, and the
        application's model then publishes a change that the `Tree` could not tell from any other. It
        goes with `W5.5`.
        - [x] Built on the conductor's choices, to confirm with the developer: no public addition, and a
          glide only for the data change that answers a drop of the `Tree`'s own reorder drag (the `Tree`
          marks the drop before it calls the delegate; any other data change paints at once, as
          before). The way of the `Grid`'s rows: each whole paint of a reorder drag records the rows it
          draws (stable id and drawn top, at most 128); after the change each row drawn elsewhere
          glides from its old place on one progress under `spring.spatial`, on whole device pixels;
          drawn live, no bitmap; the dragged row and its children drawn last, above the rows they
          cross; the state (hit test, selection, focus, UI Automation rectangle) at rest from the
          change on.
          - One departure from the choices: the block (4,288 bytes) comes at the drag's first whole
            paint, not at the drop: the record must exist at the drop, and reading the rows there would
            ask the model. It goes at the landing, or at the first whole paint after a drag that no
            change answered. A `Tree` at rest holds one empty pointer more (1,112 bytes in Release).
          - Lands at once (each tested, with 0 bytes held and no tick asked a frame later): reduced
            motion, hidden, disabled, a new model, a change of row height, size, DPI, density or flow
            direction, a scroll by the application or the user, a change with no drop, a reset of the
            interaction state, a collapse, the `Tree` taken out of its host. A second drop under a
            glide starts every row from where it is drawn (18 rows kept their place, 0 jumped). A drop
            whose delegate publishes nothing glides nothing.
          - Cost (the worker's logs, read by the conductor; Release, 26 rows in view, a row moved across
            ten): 38 frames to rest where there were none, each asking the model 9 counts and 28 items
            (342 and 1,064 in all); the change's first paint asks what it asked before; the drop makes
            6 model calls from the release to the delegate, as before. The 38 glide frames allocate
            nothing in Release. Region frames equal whole frames at 96 and 120 DPI (41 frames each, 0
            differ); no glide frame paints beyond the rows' area.
          - Tests: nine in `Tests/Embedded/Embedded.Tests.TreeReorderGlide.h` (eight failed on the base,
            the ninth prints the cost), and the state "rows glide in flight" in the four host resets
            (0 model calls). The worker's runs: its tests in Debug, in Release and under the sanitizer;
            the suites `Tree`, `Accessibility`, `Animation` and `Embedded` in Debug; `Tree` in Release.
        - [x] FAULTS found by the conductor in the code (21 December 2026), the two that the `Grid`'s rows
          glide had: the glide's repaints (each frame, each landing in flight) are not declared to UI
          Automation; and in the frame and landing functions the repaint comes before the block is
          read again, where on an embedded host a repaint request can run the application's code (the
          `Tree`'s tick checks its lifetime only after the function returns).
          - [x] Corrected by a second worker the same day (`1d4da35f3`; its change and logs read by the
            conductor). A tenth test, with a client listening: over 38 glide frames and two landings in
            flight 40 undeclared repaints and 42 whole publications before, 0 and 0 after (40 incremental
            publications), the same in Debug, in Release and under the sanitizer. Both repaints are
            declared, and each is made last, after the block is written or released. Its runs: the
            suites `Tree` and `Accessibility` in Debug; the glide's tests in the three configurations.
          - [x] Open, read and not tested: six callers of the landing (`SetModel`, `OnEnabledChanged`,
            `NotifyDataChanged`, the expand or collapse, `OnMouseLeave`, `OnCaptureLost`) go on using the `Tree` after
            the landing's repaint request. The embedded host's callback says that "direct setters may notify
            immediately" and that it "may retire or replace retained controls" (`include/DxUi/Embedded.h`). Whether a
            control can be destroyed inside its own setter that way is not established; the `Grid`'s landings have the
            same shape. No test runs the application's code inside a glide's repaint request (the worker found no seam
            for it). An independent review of both glides has the question since 21 December 2026. Reconciled on 23
            December 2026: answered and corrected by `e528797b4`, as recorded below.
        - [x] Independent review of both rows glides (21 December 2026, read only, on `1d4da35f3`; its main
          findings checked by the conductor in the code). Its verdict: neither glide is safe to ship as
          it is. For the `Tree`:
          - [x] The question above is a real fault. On an embedded host a repaint request calls the
            application at once (`EmbeddedHost::RequestPreparation`), held back only while the view is
            hidden, empty, detaching, preparing, already asked or inside an input call: not inside
            `AdvanceAnimation`, `SetVisible`, `SetEnabled`, `SetModel`, `NotifyDataChanged` or
            `ResetInteractionState`. The six callers named above then read the `Tree` with no lifetime
            check, where the rest of the library takes a lifetime token and checks it. The way out:
            each of them is followed by a whole repaint anyway, so the landing asks for none there.
          - [x] The drop's mark works only inside the delegate's call: the drop's own repaint paints
            before a change published later, and that paint drops the mark; a delegate that publishes
            its change as two notifications glides nothing (the second lands the first); another
            change published in the call before the drop's own takes the mark. The specification's
            "in the callback or later" says more than the code does.
          - [x] Suspected: a second drop starts from a stale record when the glide's frames are region
            paints (only whole paints of a drag record), as the `Grid`'s does (below).
          - [x] Corrected by a worker on 21 December 2026, on this branch the same day (`e528797b4`), each with
            its test first; the conductor read the change and the logs:
            - The landing asks for a repaint only where its caller asks for it: the expand or collapse, which
              checks the `Tree`'s lifetime right after. The five others are followed by a whole repaint under
              their own check. A test has the application destroy the `Tree` inside the repaint request for
              eight causes. Before, under the sanitizer: use after free for six of them (the hide and the
              glide's own frame were already safe); after: 0 reports.
            - A further notification before the `Tree`'s next paint joins the pending change: a delegate that
              publishes its move as two notifications glides (6 rows glide where 0 did). A change published
              after the drop's paint is drawn at once, as before: the texts now say "inside the delegate's
              call, before the `Tree`'s next paint".
            - The suspicion is a real fault: a drag's frames become region paints once the press's selection
              look has settled, and record nothing. Before: 5 of 8 rows jumped at a second drop, by up to 5
              DIP; after: 0. The record now holds the rows at rest, and the drop adds the offset each row is
              drawn at. No model call added; 38 glide frames still allocate nothing in Release.
            - One more fault, found by the worker: a second drag pressed, moved and released between two
              frames during a glide used the FIRST drag's record (3 rows drawn off their places). A record
              now serves its own drag alone: such a drop is drawn at once.
            - The worker's runs, in its logs: the thirteen tests in Debug, in Release and under the sanitizer;
              the suites `Tree` and `Accessibility` in Debug. The conductor's quick checks pass.
            - Deferred to the plan of deferred tests (`T8` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December
              2026, by the developer's decision ("user visible only"). The runs it names belong to this branch's final
              proof round. Not done: the conductor's own build and runs (the next round). Not tested: another change
              that takes the mark inside the call before the drop's own (by reading, the drop now joins it and glides);
              the paint that starts a glide dropping a remaining mark (by reading).
        - [x] Not done: the conductor's own build and runs (the next round); the glide in High Contrast
          (it is not excluded, and no test runs it there); the chevron turn and the spinner under a
          glide (not tested); a look on screen at rows that cross.
          - [x] The glide in High Contrast, with a chevron turning and with a row that loads, is tested since the night
            of 23 to 24 December 2026 (`aee5d5b3f`, a worker's): `TestTreeReorderGlideInHighContrast` (100 and 150%: no
            row off the device pixels, the end equal to a `Tree` given the order at once),
            `TestTreeReorderGlideWhileAChevronTurns` and `TestTreeReorderGlideWhileARowLoads` (every region frame
            equals a whole paint, and the end is equal). The `Tree` has no spinner: a row that is not there yet shows
            its pulsing placeholder bars, and that is what is tested. Three temporary faults fail them by name. Not
            tested: a drop during the rows' own expansion slide (by reading, it is drawn at once). The look on screen
            at rows that cross is `T37` of the plan of deferred tests. The conductor's own run on `c24e09083` is
            recorded with the drag after a lost left release (the tab drag picture, the gesture follow-ups).
          - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
            the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
            under the sanitizer. The drop during the rows' own expansion slide is `T41` of the plan of deferred tests.
        - Moved to the audit simplifications plan (`SIM2`) on 23 December 2026: the one rows glide settles both points.
          Open: with several rows selected and dragged, only the dragged row and its children are drawn above; the
          other selected rows glide in their order. The record, the key and the landing are written twice (the `Grid`'s
          rows glide and this one): not factored.
        - Decided by the conductor on the night of 23 December 2026, while the developer was away, to confirm: kept as
          built (`D3` of `MotionTestGapsFollowUp_2026-12-23.md`). To put to the developer, with the choices above: the
          scroll anchor at a data change follows the first row of the last paint, as before this work. When that row is
          the dropped row the view scrolls with it, and the glide runs from the drawn places to the places on screen.
        - Answered by the developer on 24 December 2026 ("Keep view still"): built in `50401e9f1`. At a drop the anchor
          is forgotten when the drag carries its row, so the scroll offset stays and the rows after the dragged rows
          close the gap. `D3` of the plan of deferred tests has the detail; `F33` and `F34` of the plan of older faults
          have what is left.
      - [x] The `Grid`'s row hover fades in and out under `spring.micro` on this branch since 20 December
        2026 (`b35484390`), built by a worker on the `Tree`'s model: four slots in the motion block, each
        with the row's stable id, released at rest (no byte more at rest). Only the fill moves, with the
        colours drawn from it (a marquee's track, a swatch's border and translucent fill); a selected row
        shows its selection. Rows "Grid row hover in" and "Grid row hover out" (75 `Row` lines on the tip),
        three tests in the paint region group.
        - Lands at once: reduced motion, before the first paint, no host, disabled, hidden, rainbow mode
          (a rainbow row's text follows its fill), a reset of the interaction state, and the fill fading
          in at a model change, a group toggle, a touch pan or a key. It fades in High Contrast.
        - Decided by the conductor for the `Grid`, whose paint asks the model: a fade frame asks the cells
          of the fading rows it repaints, as any repaint does; the pointer move asks no cell more than
          before; a row that is pending, unresolved or whose read fails shows its state at once and is
          never read for the fade. Accepted by the developer on 20 December 2026 (below).
        - The cost, from the worker's kept log (4 columns, 1280x720): a hover change from one row to the
          next repainted 50,720 pixels and asked 8 cells in one frame; it now does that and then, over 15
          frames at 60 Hz, repaints 760,800 pixels and asks 120 cells more (at most 8 in a frame,
          asserted). Under reduced motion it is as before. A pending row entered and left has none of
          its cells asked. The pointer entering or leaving the `Grid` repaints it whole once, as before,
          then 15 frames of one row (380,400 pixels, 60 cells). In Release a crossing of six rows in six
          frames allocates once (the block) and nothing in its frames; at most four rows fade at once.
          The `FX9` hover gate runs under reduced motion and does not see the fade.
        - Older tests changed, their assertions kept: the cut region test of the `Grid` waits for the
          hover fills to land before it asserts that no frame is asked; the embedded tooltip mark test's
          settle loop is longer (it now covers the tooltip fade and this one: the two changes met there,
          and the conductor kept both waits at the merge).
        - The worker's runs: the catalog and the paint region group in Debug, in Release and with the
          sanitizer (63 rows on its base, 187 runs, 0 failed; the two rows failed 6 times before the
          change); the suites `Grid`, `Animation`, `Accessibility`, `Rendering`, `Tooltip` and `Control`
          whole in Debug, `Grid` and `Animation` in Release, `Embedded` whole in both.
        - Checked by the conductor: the library change, read whole; the worker's kept logs (the figures
          above); format, documentation, plan anchors, motion core, changelog and retained cache registry
          on the merged tip.
        - [x] Decided by the developer on 20 December 2026 ("Yes, accept"): the fade may ask the model
          again at each of its frames, as built. The two other ways put to the developer are not taken:
          a hover that stays instant, and a fade that keeps what the row drew. The conductor's reading,
          to tell the developer: the same holds for the fade of the `Grid`'s selection highlight, whose
          frames repaint their rows in the same way.
        - [x] The conductor's own build and runs (`90d1512e7`, 21 December 2026, the RTX 5080): the suites `Grid`,
          `Tree`, `ComboBox`, `Accessibility`, `Animation`, `Control`, `NewControls`, `Rendering`, `Tooltip`
          and `Embedded` pass whole in Debug and in Release; the catalog counts 74 rows in three themes
          there (220 runs, none failed, no frozen picture failed). The conductor's logs repeat the worker's
          figures: a hover change from one row to the next asks 1 cell, its frame repaints 50,720 pixels
          and asks 8 cells, then 15 fade frames repaint 760,800 pixels and ask 120 cells (at most 8 in
          one); in Release a crossing of six rows allocates once, in the first move, and nothing in its
          frames. The embedded tooltip mark test passes with the wait kept at the merge.
        - [x] Not done: the suites that hover a `Grid` row and were not run by name
          (`GridMultilineRendering`, `GridVirtualRows`, `ScrollFeel`); the sanitizer on the merged tip; the
          frozen pictures in the gallery.
          - [x] The picture is made since the night of 23 to 24 December 2026: the gallery tile `Grid / Row hover (half
            way)` (the worker's six commits and what was read and looked at are recorded with the pictures the
            documentation of part 1 lacked).
          - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
            the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
            under the sanitizer.
      - [x] The `Grid`'s selection highlight fades in and out under `spring.micro` on this branch since
        21 December 2026 (`70ab9dcf8`), written by a second worker on 20 December and proven and
        committed by a third. A change records, on its own stack, the rows around the view before it
        (the rows in view and one on each side, at most 128, each Ready row by its stable id) and
        compares them after it, up to the fifth row that changed: never the whole selection, and no
        copy of it. Up to four looks move at once, in the motion block, beside the hover fills. Every
        colour that depends on the selection moves with the one progress, in both visual modes: the row
        fill, the text, the busy glyph, the progress bar, the icon glyph, the checkbox, the swatch, the
        badge, the focus ring and the current cell ring. A change of more than four rows in view,
        select all, a new model, a change of selection mode, a data change, more than 128 rows around
        the view, reduced motion, High Contrast, rainbow mode and a host that resets its interaction
        state land at once; a row out of view or not Ready takes its look at once. No new public
        member; a `Grid` at rest holds no byte more.
        - [x] Figures (the worker's Debug run on the embedded host, 1280 x 720, four columns, rows of
          20 DIP, read in its logs by the conductor): a click from one row to the next asks 2 cells and
          41 row ids at the change, where the same click with reduced motion asks 2 cells and 5 ids
          (36 more: the rows around the view, asked again); its frame repaints the whole `Grid`
          (921,600 pixels, 140 cells), as before this work; then 15 fade frames repaint 760,800 pixels
          and ask 120 cells (one row alone: 380,400 and 60). In Release a held arrow key moves at most
          four looks and allocates nothing in its frames; with 100,000 rows selected, adding or
          removing one row in view allocates nothing for the fade.
        - [x] The worker's runs: the embedded groups of the `Grid`, the catalog (rows "Grid selection
          in" and "out" at 30, 60, 144 and 240 Hz) and the UI Automation test in Debug, in Release and
          with the sanitizer; the suites `Grid`, `Accessibility`, `Animation` and `Embedded` whole in
          Debug and in Release. Selection events are raised at the change and none over the fade. One
          existing assertion changed: the catalog expects no start in High Contrast for the two new
          rows, as for the `Tree`'s. Checked by the conductor: the capture and the compare, read whole;
          the figures in the kept logs; the quick checks on the merged tip.
        - [x] The conductor's own build and runs (`cc8a3d46a`, 21 December 2026, the RTX 5080): the suites
          `Grid`, `Accessibility`, `Animation`, `Control` and `Embedded` pass in Debug and Release. A
          change asks 2 cells and 41 ids; 15 fade frames after it; under a held arrow key at most 4
          rows' looks move at once, with 0 allocations in the frames in Release (984 in Debug, the
          iterator proxies); at a change in Release: select all 3 allocations, Shift+Down to 100,000
          rows 1 (of 800,047 bytes), Ctrl+click 0, none of them the fade's.
        - Deferred to the plan of deferred tests (`T3` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026,
          by the developer's decision ("user visible only"). The runs it names belong to this branch's final proof
          round. Not done: the suites whole with the sanitizer; the final UI Automation test was never seen failing on
          the base (an earlier version of it was); the allocations at a change before this work (the "before" run
          stopped at its first new test); the frozen pictures in the gallery.
        - Decided by the conductor on the night of 23 December 2026, while the developer was away, to confirm: kept as
          built (`D2` of `MotionTestGapsFollowUp_2026-12-23.md`). Open: the record asks the model again for the id of
          every Ready row around the view (36 ids more at each change in the figures above), where the last paint asked
          for the same ids. The specification and the changelog state it. To reuse the ids of the last paint, or to
          keep.
        - Deferred to the plan of deferred tests (`T4` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026,
          by the developer's decision ("user visible only"). Open: the test that hears the UI Automation events proves
          "none over the fade" only by its exact counts: the fade runs on the real clock inside the window in which the
          client listens, so no frame is left for the test clock. To drive on the test clock.
        - A single selection is compared like a multiple one, over the rows in view, where the `Tree`
          compares its two rows: the same counts result and the specification states the difference.
      - [x] FAULT of this branch, found on 21 December 2026 by the sanitizer, not shipped, corrected the
        same day (`8e82aa264`): a `Tree`
        calls its model while its host goes away. A row whose hover fill is in flight when the host
        detaches is landed by `Tree::OnMouseLeave`, and the landing repaints the row, whose rectangle
        is worked out from `GetVisibleItemCount` (`Tree::GetVerticalScrollableExtent`). On `main` the
        same handler invalidates the whole `Tree` and calls nothing of the model. The existing test
        `TestScrollbarRetargetStartsFromTheClock` (group `unseen-motion`) destroys its model before its
        view: with the sanitizer it stops there (stack-use-after-scope), on this branch since the
        `Tree`'s row hover fade, so nothing after it in that group was covered by the sanitizer. Read
        by the conductor in the code and in the worker's two logs (with and without the `Grid`
        selection fade: the same report). The test keeps its order.
        - [x] The correction: while the host resets its interaction state (a detach, a host destroyed,
          a root replaced, `ResetInteractionState`), `Tree::InvalidateHoverRows` works out no row and
          repaints the whole `Tree`, as `main` does; every landing of a hover fill repaints through
          it. New tests bring a `Tree` and a `Grid` into seven states (a hovered row at rest, a hover
          fill in flight, a selection look in flight, a hot scroll bar thumb, the thumb dragged, a
          tooltip shown from a row, the focus on a row), then count every call of the model, the
          delegate and the row availability interface over each of the four resets, the model kept
          alive so that a plain Debug build fails. Before, on the `Tree`: 2 calls with a hover fill in
          flight and 1 with a tooltip shown from a row, at each reset (`GetVisibleItemCount`), 0 in the
          five other states; after: 0 everywhere. The `Grid` asked nothing in any state before the
          correction, and its code is not changed. The specification states the rule for both.
        - [x] The worker's runs: the new tests failing on the base and passing after, in Debug and in
          Release; with the sanitizer, the group `unseen-motion` whole (17 tests, no report: it runs
          past the test where it stopped), `paint-regions`, `control-motion` and the new tests; the
          suites `Tree`, `Grid`, `Animation`, `Accessibility` and `Embedded` whole in Debug, `Tree`,
          `Grid` and `Embedded` in Release. Checked by the conductor: the change, read; the kept logs
          (56 state and reset pairs, 8 with calls before, none after); the quick checks on the merged
          tip.
        - [x] The conductor's own build and runs (`cc8a3d46a`, 21 December 2026, the RTX 5080): the suites
          `Tree`, `Grid` and `Embedded` pass in Debug and Release, the two new tests among them (a
          `Tree`, then a `Grid`, asks its model nothing at a detach, a destroyed host, a root replaced
          or `ResetInteractionState`).
        - Deferred to the plan of deferred tests (`T5` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026,
          by the developer's decision ("user visible only"). Not done: the same states on the window host; states the
          tests do not reach: a row drag in progress (the `Tree`'s reorder, a `Grid` column drag or resize), a touch
          pan in progress.
    - `TextField` focus border and ring (`spring.micro`); the caret's `curve.blink` is closed above (the caret
      stays on its own clock).
    - `TabControl` page change (`curve.page` cross-fade); its tab reorder is the tab drag picture.
      - [x] The page change cross-fades under `curve.page` on this branch since 21 December 2026
        (`a6fcb8854`), on the conductor's choices: the `PageHost`'s mechanism and no second one (the
        page that leaves drawn from a snapshot inside the page snapshot budget, the page that arrives
        painted live under a layer while it fades, the mode from `ResolvePageTransitionMode`); the
        selection, the pages' hidden state, the hit test and the events change at once and only the
        picture fades; no new public member. The picture is made at the change, before the page that
        leaves is hidden, and released when the fade lands. A second change under a fade pictures what
        the fade shows, so one picture is held. It lands at once, with no picture, under reduced
        motion, before the first paint, hidden, disabled, in a window not seen, outside the view, over
        the budget, or where the picture cannot be made; a fade in flight lands at a structural change,
        a size, direction or density change, a disable, a hide, a detach, and at a paint under another
        DPI, theme or device. High Contrast fades, as the `PageHost` does.
        - [x] Figures (the worker's runs on the embedded host, read in its logs by the conductor): the
          picture of a 1280 x 688 page area is 3,522,560 bytes at 100% and 10,787,840 at 175% (budget
          16 MiB); a fade is 9, 16, 37 and 61 frames at 30, 60, 144 and 240 Hz; the page that leaves is
          painted 0 times over a fade and the page that arrives 16 times; on a 400 x 120 control the
          39 frames after a change repaint 881,231 pixels where the chrome alone repainted 118,881
          (while both move, the page area and the header strip make the whole control, never the
          view); nothing allocated in a frame once warm; `sizeof(TabControl)` grows by 8 bytes (the
          place of the last paint, at which the picture is made), 872 in Debug and 800 in Release.
        - [x] The worker's runs: the new tests and the catalog failing on the base; the catalog in
          Debug, in Release and with the sanitizer; the suites `Control`, `NewControls`, `Animation`,
          `Rendering`, `Accessibility`, `WindowHost` and `Embedded` whole in Debug, `Animation`,
          `Rendering`, `Control` and `Embedded` in Release. Assertions changed: the selected tab's
          change starts two fields (the chrome, then the page area) where it started one, and a
          disabled control lands two; "frames in flight repaint the header strip only" is checked
          after the fade's 17 frames, not after one; the catalog row of the chrome expects 2 starts,
          and a new row "TabControl page change" follows the second start (a new field of the row and
          a change of the shared row runner); the size constant of the memory test is raised by 8.
          Checked by the conductor: the library change, read whole; the figures in the kept logs; the
          quick checks on the merged tip.
        - [x] Decided by the developer on 21 December 2026 ("Yes, paint live"): the page that arrives stays
          painted live at each frame of the fade, as built and as the `PageHost` does; no second picture.
          What was put to the developer: the page that arrives is painted live at each frame of the fade,
          so a page holding a `Grid` is asked its cells again at each one: in Release 1,536 cells over
          one change (16 paints of 96 cells: 4 columns, 1280 x 720) where one paint asks 96. The
          `PageHost` does the same since part 1. The other way is a second picture for the page that
          arrives: one paint, twice the memory for 250 ms, and a page that shows no change of its own
          during the fade. The worker read the Debug figures as "no more than before" (3,648 against
          3,840): in Debug every frame is checked against a whole reference paint, which asks the
          cells too; the base was not run in Release.
        - [x] A picture made for a fade was kept while the window was hidden, until the window
          painted again and the first tick landed the fade (a hide within the 250 ms of a fade). The
          `PageHost`'s picture was kept in the same way. A change in a hidden window makes no picture.
          Corrected for the four holders below in the host's release while unseen (`W10.1`), on this
          branch since 21 December 2026 (`20fd2fed0`, and `81e23a405` by the conductor).
          - Read in the code by the conductor (21 December 2026): four motions hold a bitmap of the one
            snapshot mechanism until they land: the `PageHost` transition, this page fade, a panel's
            layout glide (the removed children) and the `Tree`'s collapse ghost. A hidden embedded
            view tells its controls (`EmbeddedHost::SetVisible` calls `OnHidden` on the root), and
            each of the four lands there. A native window hidden or minimized tells no control.
          - [x] Built by a worker on 21 December 2026, on the conductor's choice: the native host, at
            its release while unseen (`ControlHost::ReleaseUnseenVideoMemoryNow`, before the trim)
            and when the application declares it not visible (`SetNativePresentationVisible`), lands
            only the motions that hold a picture, through each control's own landing
            (`PageTransitionAccess::LandUnseenPictures`). One walk finds the holders and calls
            nothing; each is landed only while it lives and is still on that host, since a
            `PageHost` landing detaches the page that left (application code). No new public member
            (two friend lines in the public header); nothing is paid at the show.
            - Measured by the worker (WARP, a 480 x 320 window, its logs read by the conductor), the
              same for a hide, a minimize and the presentation turned off: held after the release
              before the change 748,800 bytes (`TabControl` page change), 864,000 (`PageHost`
              transition), 78,496 (`StackPanel` glide) and 447,552 (`Tree` collapse); 0 after it.
              Over 600 ms unseen: no render, present, tick or timer. Shown again, the first frame
              is the frame at rest (before the change it was not, for the `PageHost` and the glide).
            - Tests (`Tests/Controls/Controls.Tests.VideoMemory.cpp`, in the `WindowHost` suite):
              the twelve picture cases and four cases where the landing's application code takes
              the root away or destroys another holder. All sixteen failed with the landing switched
              off in the same build (not on a build of the base) and pass with it, in Debug, in
              Release and under the sanitizer. Two guards for a hidden embedded view pass.
            - The worker's suites: `WindowHost`, `NewControls`, `Control`, `Animation` and `Tree` in
              Debug, `WindowHost` in Release; the page transition and motion catalog groups in both.
            - [x] Found by the conductor in the code: the walk's list allocates inside functions
              that do not throw, with no fatal path at the site. Corrected by the conductor the
              same day, as the window host does elsewhere (`Failure::FailAllocation`).
            - [x] The conductor's own build and runs (`81e23a405`, 21 December 2026, the RTX 5080): the
              suites `WindowHost`, `NewControls`, `Control`, `Animation`, `Tree`, `Rendering`, `Grid`
              and `Embedded` pass in Debug; the same and `Accessibility` pass in Release. The twelve
              picture cases print the worker's figures in both (748,800, 864,000, 78,496 and 447,552
              bytes held before, 0 after the release, 0 after 600 ms unseen). `Accessibility` stopped
              in Debug at a timing test (under "Checks owed across items").
            - Deferred to the plan of deferred tests (`T6` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December
              2026, by the developer's decision ("user visible only"). The runs it names belong to this branch's final
              proof round. Not done: a hardware adapter and the composition swap chain for the new tests; the whole
              suites under the sanitizer.
            - [x] Open: a window hidden only through an ancestor gets no message and keeps its pictures until it is
              shown. Reconciled on 23 December 2026: stated as a limit in the controls specification; whether every
              state change under a hidden or minimised parent window should land at once is the open question under
              `W5.14`.
          - Decided by the conductor on the night of 23 December 2026, while the developer was away, to confirm: kept
            as built (`D4` of `MotionTestGapsFollowUp_2026-12-23.md`). To put to the developer: the wider way, not
            taken: the native host calling `OnHidden` on its root, as the embedded host does. It would also free, while
            the window is hidden or minimized, a `Grid`'s cell text layouts, a rich editor's layout and a `FlexPanel`'s
            measures, and a restore would then pay to build them again (a large rich document is laid out again at each
            restore). It also calls an application's own `OnHidden` override at a time it is not called today. Memory
            while hidden against the time of a restore: to measure before the question is put.
        - [x] Open: the overlay of the page that arrives (`PaintOverlay`) is drawn at full opacity during the fade.
          Reconciled on 23 December 2026: stated as a limit in the controls specification; no fade of that overlay is
          planned.
        - [x] The conductor's own build and runs (`cc8a3d46a`, 21 December 2026, the RTX 5080): the suites
          `NewControls`, `Control`, `Animation`, `Accessibility`, `Rendering` and `Embedded` pass in
          Debug and Release; the catalog passes in both (80 rows, 232 runs, 0 failed; on the window
          host 0 failed). A page change to a `Grid` page of 1280 x 720: the picture 3,522,560 bytes at
          100% and 10,787,840 at 175%; over the fade the `Grid` is asked 1,536 cells in Release (3,648
          in Debug, the verifier's reference paints) against 96 under reduced motion: the figure of
          the decision to put to the developer above.
        - Deferred to the plan of deferred tests (`T7` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026,
          by the developer's decision ("user visible only"). The runs it names belong to this branch's final proof
          round. Not done: the sanitizer beyond the catalog; ClearType on a window host (the embedded host draws
          grayscale; the arriving page's text is grayscale inside the layer and returns at the landing, as the
          `PageHost`'s); the time of the frame that makes the picture; a destroy under a fade beyond the detach; an
          ancestor scrolled between the last paint and the change (the picture is made at the place of the last paint;
          not checked by the conductor); the frozen pictures in the gallery.
    - `TagPicker` hover, press and selection (`spring.micro`).
    - [x] Popup elevation: DROPPED by the developer on 23 December 2026 ("Yes, drop it"). The first plan's text named a
      cross-fade of two cached nine-slice shadows (`W4.4`), which was closed unbuilt on 23 November 2026; and since
      `W5.12` (7 December 2026) a popup window takes its border and its shadow from the system, so the library has no
      shadow of its own to fade there. No code, no row in the catalog, nothing replaces it. Building it later would be
      a new plan item (the library drawing popup shadows itself again).
  - **Gate**: as in part 1: a catalog test drives each row's state change on `FX11` and requires one `MotionValue`
    start; `G14` at 30/60/144/240 Hz; 0 ticks after settle and under reduced motion; a tooling test finds 0 transition
    fields or `EvaluateEasing` calls outside the motion core; harness gallery captures at frozen progress 0, 0.5 and 1
    per row in Light, Dark and High Contrast; 0 allocations per animated frame on the window host.
  - **Needs**: nothing new. **Size**: L.

- [x] **W5.5 Layout transitions (rest).**
  - **Closed** at the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
    checks owed): every row below is ticked. What the item leaves open, and where it is kept, is in the Implementation
    record at the end of this plan.
  - **Part 1**: the shared before/after recorder, the `Tree`'s expand and collapse
    glide (`Tree::BeginTreeExpansionAnimation` (`src/Controls/DxUi.Tree.cpp:4674`)), and `StackPanel`'s opt-in
    `SetLayoutTransitionEnabled` (`src/Controls/DxUi.Controls.cpp:13002`) (off by default)
    ([fragment](https://github.com/RedSalamanders/DxUi/blob/76dfd0b6fe2a54915b5a859657ad56abd69551b5/Changes/2026-12-08-layout-transitions.md)).
  - **Why**: panels, `Grid` rows and `TabControl` reorder still jump.
  - **Change**:
    - [x] `FlexPanel` and `FormPanel` adopt the
      recorder (`FlexPanel::ApplyLayout` (`src/Controls/DxUi.Layout.cpp:1771`)), opt-in per
      panel (`SetLayoutTransitionEnabled`, off by default). Built in part 1 (13 December 2026): a wrapped `FlexPanel`
      child glides in X and in Y; in a `FormPanel` the rows below a field that grows glide. Not tested: a layout pass
      that stops midway (only passes refused before any bounds are set); the size of the two panels before the change
      was not measured (the new flag sits in existing padding by reading).
    - [x] A removed child fades out as a short-lived picture from `W5.6`'s snapshot. Built on 18 December 2026 for
      the three panels with the layout transition on (`StackPanel`, `FlexPanel`, `FormPanel`, through their shared
      block). The conductor's runs on 19 December 2026, in Debug: the suites `Embedded`, `Control` and `Animation`
      pass whole on the fade's commits, and the panel glide tests pass whole with the correction below.
      - How: the picture is made inside `Panel::TakeChild`, while the child is still the panel's
        (`PaintExtentAccess::CaptureRemovedChild`, through the page snapshot's renderer on a context of the block's
        own). After the call the panel holds ids and the picture, never a pointer to the child. The next layout
        pass fades the picture with `curve.fade` and scales it toward 0.92, under the children; it takes no input
        and is not in UI Automation. All of a panel's pictures count against the 16 MiB page snapshot budget; over
        it, under reduced motion, before the first glide or with the setter off, the child disappears at once as
        before. A picture is released when its fade ends, when the glide lands, the frame after a device change,
        and when a later pass still shows the child (its removal was refused).
      - Cost, by the author's test: the glide block grows by 56 bytes (1,752, 4,552 and 40,456 bytes for 3, 10 and
        100 children); one bitmap per removal; 0 allocations per frame in 19 frames of a fade.
      - Tests (`Tests/Embedded/Embedded.Tests.PanelGlide.h`, tests 23 to 30), run by the author in Debug, Release
        and under the sanitizer: the fade starts (failed before the change), no picture in the four cases above
        (passed at once), the releases (failed before), a change during the fade and one picture per child (failed
        before), no allocation per frame (passed at once), `FlexPanel` and `FormPanel` (failed before), region
        frames equal whole frames at 96 and 120 DPI (passed at once). The existing
        `TestStackGlideAppearsAndRemoves` changed its expectation: the removed child is now drawn where it was.
      - Not tested: the glide on the window host (the embedded host and the gallery only); a hardware adapter; a
        panel under a transform that is not a translation (no picture is made: read, not tested).
        `ClearChildren` removes at once by design, and the specification says so.
      - [x] Found by the conductor in the code: the child's picture was painted (application code) after the last
        focus and capture guards of `Panel::TakeChild` and before the slot is released. The lifetimes and the host
        were checked again after it; a focus or a capture that the paint put into the child was not. Corrected on
        19 December 2026: the picture is made before those two guards. Test 31 of the panel glide tests
        (`TestStackRemovedChildPaintTakingFocusIsKept`, a child whose paint takes the focus), run by the conductor
        in Debug without and with the correction: without it the removal returned the child, out of its panel and
        holding the focus (the test fails on that); with it the removal returns nothing, the child stays in its
        panel with the focus, and the next pass releases the picture already made (32,000 bytes).
      - Learned from that test, and now in the specification: a control outside the library that does not declare
        where it paints (`DeclarePaintOverhang`) has no bounded painted extent, so no picture is made for it: it
        disappears at once, and its `Paint` is not called by the removal. The first version of test 31 failed for
        that reason and not for the fault.
    - [x] `Grid` visible rows glide after a sort or an insert.
      - [x] Built by a worker on 21 December 2026 and on this branch the same day (`c436accc9`), on the
        conductor's choices: opt-in and off by default, as the panels' glide
        (`Grid::SetLayoutTransitionEnabled` and `Grid::IsLayoutTransitionEnabled`, the only public
        additions). The conductor read the change and the worker's logs; it has not built it yet.
        - How: every whole paint with the setter on records the Ready rows it draws (stable id and drawn
          top), at most 128, with the geometry they were drawn under. `NotifyDataChanged` only notes the
          change and asks the model nothing. The first whole paint after it starts each recorded row that
          it draws at another place from its old place, all on one progress under `spring.spatial`. Only
          the drawing moves: the hit test, the hover, the selection, the focus and UI Automation read
          the rows at rest from the change on. A second change under a glide starts each row from where
          it is drawn.
        - At once, with no glide: a row that enters or leaves the view, a row that is not Ready, the
          default ids (the row indices), more than 128 rows in view, reduced motion, a `Grid` hidden,
          disabled, not yet painted or in no host. A glide in flight lands at each of these and at a new
          model, a change of the columns, the row height, the size, the DPI, the density, the flow
          direction or the scroll offset, a group toggled, the setter turned off and the four resets of
          the host (no model call there).
        - Cost, in the worker's Release log (1280 x 720, 4 columns, a sort): with the setter off the
          change's paint asks 100 cells and 85 ids, then no frame; with it on the same paint, then 39
          frames of 100 cells and 25 ids each (3,900 cells and 975 ids for one glide). A glide frame
          makes 0 allocations in Release; in Debug 26, as any region frame of a `Grid` does there (a
          hover frame at rest too). A `Grid` with the setter on holds one block of 6,400 bytes from its
          first whole paint until the setter is turned off; with it off, an empty pointer.
          `sizeof(Grid)` is 1,416 bytes in Release and 1,608 in Debug, 8 more than before by the
          worker's derivation (the size before was not measured).
        - Tests (`Tests/Embedded/Embedded.Tests.GridRowGlide.h`, ten tests, in the `Embedded` suite and
          alone with `--test-grid-rows-glide`), run by the worker in Debug, in Release and under the
          sanitizer: all pass. With the setter off, seven of them fail (the worker kept the logs) and
          three pass by design (they say that nothing happens). Region frames equal whole frames over
          42 frames at 96 and at 120 DPI, with a hover and a click under the glide. The reset tests
          gained the state "rows glide in flight": 0 model calls at the four resets. The worker's
          suites: `Grid`, `Accessibility`, `Animation`, `Rendering` and `Embedded` in Debug; `Grid`,
          `Animation` and `Embedded` in Release.
        - [x] Found by the conductor in the code: the glide's repaints were not declared to UI Automation
          (`Grid::AdvanceRowGlide`, `Grid::LandRowGlide` and the setter repainted the body with no
          attestation). With a UI Automation client, each of the 39 frames then made the next
          accessibility publication a whole one, although nothing changes for it during the glide.
          Corrected by the worker on 21 December 2026, on this branch the same day (`d4fa132b3`): each
          of the three repaints is declared, for an exact `Grid` only.
          - Its test (test 11 of the glide's file: a client listens over 39 glide frames, the setter
            turned off in flight and a reset in flight), in the worker's Debug logs: 44 undeclared
            invalidations and 43 whole publications before; 0 and 0 after, with 39 incremental
            publications. Left out of the counts, and printed: the first publication after each data
            change (whole, since the data changed) and the reset step (2 undeclared invalidations,
            taken by the worker to be the hover exit's; not shown without a glide).
          - With it: the repaint now comes last in a glide frame and in a landing, since on an embedded
            host it can run application code; the conductor added the check that the `Grid` is still
            current after it (`13b0fc46a`, built in the next round). A hidden `Grid` now releases the glide's
            block (0 bytes held after a hide, asserted; the next whole paint makes it again).
          - The conductor was wrong on one point when it sent this back: the hover fade's frames are
            NOT declared for a `Grid` (the entry "`Grid::InvalidateHoverRows` gives the same
            declaration" under `W10.3`, with what this adds to it).
        - [x] The conductor's own build and runs of the glide as first built (`81e23a405`, 21 December
          2026, the RTX 5080): the suites `Grid`, `Animation`, `Rendering`, `Control`, `NewControls`,
          `Tree` and `Embedded` pass in Debug; the same and `Accessibility` pass in Release. Read in the
          logs: region frames equal whole frames over 42 frames (39 of the glide) at 96 and at 120 DPI
          in both; 39 glide frames make 0 allocations in Release (1,014 in Debug, 26 a frame, as a
          hover frame at rest); 3,900 cells and 975 ids over the 39 frames, 0 frames with the setter
          off; the block holds 6,400 bytes; `sizeof(Grid)` is 1,416 bytes in Release, 1,608 in Debug.
          The catalog: 84 rows, 240 runs, 0 failed.
        - Deferred to the plan of deferred tests (`T9` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026,
          by the developer's decision ("user visible only"). The runs it names belong to this branch's final proof
          round. Not done: the conductor's runs of the declared repaints and of its own check (`d4fa132b3`,
          `13b0fc46a`: the next round); "nothing changes with the setter off" against a build of the base (shown inside
          one build and by reading); a `Grid` with groups; a scroll by the user (the same path as a scroll by the
          application, by reading); the window host; a gallery tile half way through a glide; a look on screen at rows
          that cross each other during a sort.
        - [x] Independent review of both rows glides (21 December 2026, read only, on `1d4da35f3`; its main
          findings checked by the conductor in the code; the report is kept with the conductor's
          working files). Its verdict: neither glide is safe to ship as it is. For the `Grid`:
          - [x] The callers of a landing (`OnHidden`, `NotifyDataChanged`, `SetModel`,
            `OnEnabledChanged`, `OnCaptureLost`, `OnMouseLeave`, a group toggle) go on using the `Grid`
            after the landing's repaint request, which on an embedded host calls the application at
            once; the application may drop the `Grid` there (`grid->SetVisible(false)` during a glide:
            the block is reset after the request). The frame and landing functions themselves and the
            tick are right. The way out: these callers are followed by a whole repaint anyway, so the
            landing asks for none there, and a hidden `Grid` only releases the block.
          - [x] A second change starts from a stale "before" when the glide's frames are region paints
            (a `Grid` with a header that fills less than half of its window): only whole paints record,
            and the paint that starts a glide records each row at its place before the change. At the
            next change every row jumps back to its place before the first one and glides from there.
            The tests run a `Grid` whose frames are whole paints, so they pass. The specification's
            "a second change under a glide starts every row from where it is drawn" is false there.
          - [x] A class derived from `Grid` makes an undeclared invalidation at each glide frame (by
            design: its paint may draw what UI Automation reads); the documentation does not say what
            that costs with a client listening.
          - Suspected, no trigger found: a glide that lands inside a region paint asks for no repaint.
          - Found right: the clip to the body, offsets on whole device pixels, the verifier's paints
            (they record, start and land nothing), no allocation in a frame (read), the block released
            when hidden, at a host change and at rest, the setter switched during a glide. Its tests
            do not depend on real time.
          - [x] Corrected by a worker on 21 December 2026, on this branch the same day (`fa728435d`), each with
            its test first; the conductor read the change and the logs:
            - A landing asks for no repaint at all: every caller is followed by a whole repaint (the table of
              callers is in the worker's report), and a hidden `Grid` only releases the block. A test has the
              application destroy the `Grid` inside the repaint request for nine causes. Before, under the
              sanitizer: use after free at the first cause (the hide), where the run stops, so the eight
              others are faults on the base by reading only; after: 0 reports in the nine. A second pass of
              the test checks that the whole `Grid` is repainted at the next frame for eight causes.
            - The record holds the rows at rest, and the paint that starts a glide adds the offsets of the
              glide in flight before it lands. On a `Grid` 220 DIP tall in a 640 x 480 view, whose glide
              frames are region paints (asserted): 5 of 7 rows jumped at a second change before, during the
              first glide and after it landed; 0 after. No model call added; 39 glide frames still allocate
              nothing in Release, 100 cells and 25 ids a frame as before.
            - The specification, the controls guide and the fragment say what a class derived from `Grid`
              costs with a client listening.
            - The landing inside a region paint: read again, no trigger found (a glide lands in a region
              paint when its geometry differs, and the geometry's own change repaints the whole control; the
              worker did not trace every scroll and column setter).
            - The worker's runs, in its logs: the thirteen tests in Debug, in Release and under the sanitizer;
              the suites `Grid` and `Accessibility` in Debug. The conductor's quick checks pass.
            - Deferred to the plan of deferred tests (`T10` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December
              2026, by the developer's decision ("user visible only"). The runs it names belong to this branch's final
              proof round. Not done: the conductor's own build and runs (the next round). Not tested: the early returns
              of a group toggle after the landing (read as repainted by whatever changed the `Grid`).
          - [x] The same shape in part 1's code, on `main` too: the panels' `LandLayoutGlide` asks for its frame and
            then writes the glide and may release it (`src/Controls/DxUi.PanelLayoutGlide.cpp` near line 514), and its
            callers go on. Not assigned yet; after the two workers. Reconciled on 23 December 2026: corrected
            (`46fb99c70`, `e560d2ee0`): the landing asks for its frame last.
        - [x] Decided by the developer on 21 December 2026 ("Yes, keep it"): the `Grid` keeps its opt-in
          rows glide. The setter stays, off by default; with it on, the model is asked for every row in
          view at each glide frame (the same kind of cost as the hover fade's, accepted on 20 December
          2026), and a `Grid` that fills more than half of its window repaints the whole view at each
          glide frame (the host repaints whole above half the view, `src/Controls/DxUi.cpp` near line
          3585). The specification had the first cost only and the controls guide neither: both state the
          two since the same day, and the changelog fragment no longer says "the body only".
      - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
        checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and under
        the sanitizer.
    - [x] The `TabControl` reorder glide (slice 2 of the tab drag picture). Built by a worker on 19 December 2026
      (two commits), on this branch the same day: one animated scalar under `spring.spatial`
      per tab, held only during a drag and its glide; the value is the tab's drawn leading edge and its target
      the tab's place at rest; hit testing, UI Automation and the slot arithmetic read the places at rest.
      Escape, lost capture and reordering turned off glide back; the drop lets the glides go on; a structural
      change lands at once. Eight tests in a file of their own pass in Debug, Release and with the sanitizer
      (the worker's runs; seven failed with the glide turned off, the reduced motion one passes either way).
      Measured by it (Debug, WARP, 60 Hz, a move of 76 DIP): half way at 128 ms, landed at 528 ms, overshoot
      1.51 DIP; per glide frame 0 allocations, 0 measure or arrange, 0 whole-view frames, the page never painted.
      - [x] On this branch since 19 December 2026, after the host's correction (the entry "A motion that starts
        from idle" under "Checks owed across items"). Without that correction the existing test
        `TestTabControlDragRepaintsTheHeaderBandOnly` failed with the glide ("page paints 1, whole-region frames
        1"): the slot change now starts a motion, and on the embedded host a motion begun from idle repainted
        the whole view. With both, by the host correction's worker: that test and the eight glide tests pass in
        Debug. The conductor's runs on the merged commit (`1484dffec`): the suites `Embedded` (which holds the
        glide's eight tests and that test), `Control`, `Accessibility` and `WindowHost` pass whole in Debug,
        `Embedded` and `Animation` whole in Release; the glide's lines are the worker's in both (76 DIP: half
        way at 128 ms, landed at 528 ms; 0 allocations, 0 whole-region frames, the page never painted). The
        format check and the motion core check pass. The suite `Animation` did not finish in Debug: a slow
        test of the catalog ran out of its time before the end, no check having failed (the entry "The
        window-host motion catalog" under "Checks owed across items"). Not run by the conductor: the sanitizer.
  - **Gate**: the harness gallery capture of a mid-glide panel at frozen progress 0.5: the tile `StackPanel / Mid
    glide` (18 December 2026), four buttons of which the first is taken out, held at progress 0.5 by a seam of the
    diagnostics builds (`Detail::SetLayoutGlideFrozenForTest`). Receipt:
    receipts archive, `W5.5/gallery-tiles` (100, 150 and 200% in three themes, two
    captures identical, by its author; at 100% in light each item's top is 14 device pixels from both of its rest
    positions). The conductor opened the three pictures at 200%: the removed item is faded and narrower under the
    second, the three others stand half way; in the light theme the buttons' fills are almost the tile's colour,
    so the items read by their labels only. The sheet under `docs` is not republished. Known defects to correct or
    to state as limits: in the `Tree`, a collapse glide runs one frame early under a moving ancestor, and an empty band
    `[1,1)` occurs; a `ScrollPanel` clamp jump is untested; a child held in a compositor layer is not glided. The
    one-frame lead was left out of part 1 on purpose (13 December 2026): a pixel comparison finds it, an eye does not.
  - **Needs**: `W5.6` (the snapshot). **Size**: M.

- [x] **W5.6 Connected transitions (rest).**
  - **Closed** at the reconciliation of 23 December 2026: every clause of its gate is ticked, and the one on the bytes
    of the snapshots moved to the compositor plan.
  - **Part 1**: `PageHost` (`PageHost::SetPage` (`src/Controls/DxUi.Controls.cpp:1979`)) transitions drawn from the
    pages' content, with the connected element's flight
    ([fragment](https://github.com/RedSalamanders/DxUi/blob/76dfd0b6fe2a54915b5a859657ad56abd69551b5/Changes/2026-12-07-connected-transitions.md)).
  - **Why**: what the item's gate still lacks. Part 1 left no record row for this item; the gate was compared with
    the tests on 18 December 2026, and part 1 had already proved three of its clauses.
  - **Change**: none planned; the gate's open clauses are proved or stated as limits.
  - **Gate** (the page transition tests of the suite `Embedded`, in `Embedded.Tests.PageTransitions.h`):
    - [x] A retarget mid-flight moves no element by more than 0.5 device px and keeps `|Δx'| = 0`: proved in part 1
      by `TestRetargetKeepsPositionAndVelocity`, for a connected and a plain change with two retargets each. The
      page content's position step is at most 0.5 (measured 0), its velocity step stays within 1.5 times the
      sampling error of the finite difference, and the frame after differs from the frame before by at most 2
      levels. Measured at 96 DPI only, where a DIP is a device pixel.
    - [x] A source destroyed mid-flight completes from the snapshot: proved in part 1 by
      `TestSourceDestroyedMidFlight` (two views in step, one destroys the connected source after the first frame:
      0 pixels differ) and `TestOutgoingRemovedAndHostDetachedMidFlight`. The page transition tests pass under the
      sanitizer (18 December 2026, run alone, not the whole suite).
    - [x] Reduced motion "remove" lands at once: `TestRemoveLandsInOneFrameWithNoTickAfter` (18 December 2026), for
      a connected and a plain change: no flight, no offset, no tick asked after the change, and the first frame
      differs from the old page and equals the new page at rest (0 pixels, against a view with motion whose
      transition ran to its end).
    - [x] Reduced motion "reduce" is a cross-fade only: done with `W5.14`'s `Reduce` form (its slice 4).
      `TestReduceCrossFadesAndRemoveLands` selects the form through the theme, and the gallery holds a tile of it
      (`a414310fe`).
    - [x] The harness gallery capture at frozen progress 0.5: made in part 1 by `gallery.ps1` (tile
      `pagehost-transition`, five themes at 100, 150 and 200%, under
      `Measurements/PerformanceAndMotion_2026-11-13/W5.6/gallery-tiles/`). Looked at on 18 December 2026 (150%,
      dark): the second page's text at full strength and the button near its target, so the frame at half of the
      time reads almost as the landed page.
    - Moved to the compositor plan with `W9.8` (22 December 2026): snapshot bytes counted against the layer cap
      (today a 16 MiB budget per `PageHost`).
  - **Needs**: `W5.14` for the "reduce" clause. **Size**: S.

- [x] **W5.12 Materials (rest).**
  - **Closed** at the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
    checks owed): the three rows of its gate are ticked, and what was not run in Release or under the sanitizer is paid
    by that proof.
  - **Part 1**: overlay materials no longer read the screen: the DWM transient backdrop on popup windows, the view's
    own surface blurred under in-window lists, no GDI capture
    ([fragment](https://github.com/RedSalamanders/DxUi/blob/76dfd0b6fe2a54915b5a859657ad56abd69551b5/Changes/2026-12-07-overlay-materials.md)).
  - **Why**: the item's checks are not all run.
  - **Change**: the one failing random seed (`0x5EED103F`, a blurred combo box list, window host, replayed alone) is
    explained and not corrected (13 December 2026): Direct2D on WARP draws the same shadow effect, with the same
    inputs, one level differently on a few pixels of its far tail, depending on what the device drew before. Shown
    without the library (the same two shadow passes baked whole on a new bitmap differ on 49 to 98 pixels after the
    device drew that shape under clips, never on the hardware adapter). Part 1 noted that
    `ID2D1Device::ClearResources` before the bake makes the seed pass. Dropping the backdrop cache, the popup
    surface cache or both changes nothing.
    Measured again on 18 December 2026 (receipts archive, `W5.12/`):
    - [x] The check that was unproven: no path bakes the retained shadow wrongly. `EnsurePopupShadowBitmap`
      (`src/Controls/DxUi.cpp:1105`) is reached only for a blurred surface, under a world that is a translation, on
      the cached path. Two things can be pushed on the target at that moment.
      A clip (a region rectangle's): Direct2D does not apply a clip pushed on one target to drawing into another
      (a fill of a second target under a pushed 8 by 8 clip covers 4,096 of 4,096 pixels), and
      `TestPopupShadowBakedInARegionFrameIsWhole` (the popup surface tests of the suite `Embedded`) guards it on
      the embedded host: a shadow first baked in a region frame whose rectangle lies far from the surface equals a
      fresh view's (0 pixels). The worker saw it fail with a bake emptied under such a clip (no file kept). The
      window host's region frames are covered by the parity scripts only.
      A layer (a fading page's, a render effect's, the live layer's; asked by the review of 18 December 2026): no
      layer of the library reaches the bake, because the blur, and with it the bake, is refused while a layer the
      library pushed is open (`SurfaceBackdropAccess::Prepare`); the list is then the Solid surface and draws its
      two shadow passes at each paint. The menu popup, the other owner of a retained shadow, is the root of its own
      popup window's host. `TestPopupShadowNotBakedUnderALibraryLayer` shows it for a panel at opacity 0.9 (1
      layer, no blur, no bake; at opacity 1: no layer, 1 blur, a bake) and for the incoming page of a page change
      frozen half-way. A layer pushed by application code is not seen by the library; measured, Direct2D leaves a
      bake whole under one as well: under five forms of pushed layer (an opacity, a content rectangle, a rounded
      mask, both, a layer object) the second target holds its whole fill (4,096 of 4,096 pixels), nothing of it
      reaches the first target, and `EndDraw` succeeds. Run in Debug only so far (on the part 2 branch: the popup
      surface tests end with exit code 0 and 31 passing lines).
    - [x] The seed: a named exception in the parity oracle ("Name the exception", decided by the developer on 18
      December 2026). A bake on a context of its own was no longer a choice: in Debug the seed fails unchanged (4
      pixels), with the bake on a second device context of the same device (1 pixel) and with
      `ID2D1Device::ClearResources` first (12 pixels), so part 1's note that `ClearResources` makes it pass is not
      reproduced. In Release it passes unchanged and with the second context, and fails with `ClearResources`. Every
      difference is one level, in the window's first pixel column, at step 29 of the script `combo-popup-acrylic`
      on the window host on WARP, and the pixels move when unrelated code changes. The bake alone costs, in Release
      (median of 31 on a loaded machine, indicative): on WARP 372 µs, 531 with a second context, 796 after
      `ClearResources`; on the hardware adapter 187, 291 and 342. What `ClearResources` discards that the next
      frame rebuilds was not identified.
      The exception (`kWarpRetainedPopupShadowTail` in `Tests/Support/Support.Tests.IncrementalParity.h`) applies
      only when the scene declares it (the window host scene, attached on WARP) and the script declares it and
      names its open surface with its corner radius (`combo-popup-acrylic` alone), and then only when every
      differing pixel is at most 1 level apart in each channel, has its centre outside the rounded surface, lies no
      further than 40 DIP from the surface's bounding rectangle on any side (three standard deviations of the
      list's widest shadow blur, 12 DIP, and its 4 DIP offset), and at most 128 pixels differ. Every exempted frame
      is counted and printed as a known difference; controls and UI Automation are still compared; a difference it
      does not cover says which condition failed and at which pixel. What it can still hide: a fault of the window
      host alone that leaves at most 128 pixels one level off within 40 DIP of the open list, in that script; the
      embedded host runs the same script with no exception.
      The first form of the rule, written the same day, was wrong and was corrected after the review: it took the
      surface's bounding rectangle, so it refused the 4 pixels measured above (two of them lie in the list's
      rounded bottom-left corner), and it accepted everything from the window's origin to 96 DIP past the list.
      `TestParityShadowTailExemptionIsNarrow` (suite `Rendering`) shows the rule on synthetic frames at 96 and 192
      DPI: one-level pixels next to each edge, in each rounded corner and at the reach on each side are exempted,
      and 128 of them; the same difference fails on each edge and inside each corner of the surface, one pixel
      beyond the reach on each side, at two levels, on 129 pixels, without the declaration and without an open
      surface; a control difference still fails under an exempted one. That both the scene and the script must
      declare it is checked at compile time.
      Measured in Debug on the part 2 branch (receipt `named-exception-debug.txt`): the seed replayed alone three
      times passes, each time with the known difference in 3 of 41 frames, first at step 29: 1 pixel at (0,373),
      one level, 4 pixels above the open surface (0,377)-(660,475); the script's two checked-in seeds show no
      difference and no exemption; the embedded host's combo popup tests pass and declare nothing. By arithmetic
      the 4 pixels of the other build (column 0, rows 473 to 477) are outside the rounded surface; the 12 pixels
      of the `ClearResources` build are not listed one by one, so they are not placed. Not run in Release or
      under the sanitizer.
  - **Gate**:
    - [x] The 200 window seeds in Debug, run (18 December 2026: seeds `0x5EED1000` to `0x5EED10C7`, WARP, every
      window parity script but the three negative controls, four runners at once): 197 pass. `0x5EED103F` fails as
      above, also alone. `0x5EED102F` (`render-effects`, step 18, 2 pixels of one level) and `0x5EED1070`
      (`render-effects`, step 22, 985 pixels) failed once under that load and pass alone, not explained: they are
      in the list of tests seen failing once under load. No loop over the 200 seeds is checked in.
    - [x] A short third review (18 December 2026, by reading). Its findings on the exception are corrected above:
      the rule refused a measured case, had no limit on two sides, its test missed several breaks, and only the
      first exempted frame was printed. The bake under a layer, the point it left open, is answered above. The
      receipt now holds the exception's runs.
    - [x] The focus-taking menu suites: `Menu`, `MenuResources` and `MenuResourceScaling` passed on a desktop on 14
      December 2026 (see the checks owed); `MenuTextLayoutResources` ran on 19 December 2026 (the checks owed).
  - **Needs**: nothing. **Size**: S.

- [x] **W5.13 Crisp geometry in motion (rest).**
  - **Closed** at the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
    checks owed): every row below is ticked. What the item leaves open, and where it is kept, is in the Implementation
    record at the end of this plan.
  - **Part 1**: hairlines on whole device pixels, and the device-scale paint of translated subtrees (the developer:
    "Keep it") with the new `ControlHost::GetPaintScale()` (`src/Controls/DxUi.WindowHost.cpp:4167`)
    ([fragment](https://github.com/RedSalamanders/DxUi/blob/76dfd0b6fe2a54915b5a859657ad56abd69551b5/Changes/2026-12-08-crisp-geometry.md)).
  - **Why**: several checks are open.
  - **Change**: write the gate's text. Explained in part 1 (13 December 2026) and named in the test with its
    measured bound, no product change: the 4-pixel difference of at most 2 levels on `TabControl` at 144 DPI is the
    stroke of the selected tab's border where its top-right arc meets the top edge. Direct2D alone reproduces it at
    every move from 58 device pixels down, where the border's top edge reaches device row 256: a position that is
    whole pixels only up to float rounding is rounded differently past a power of two (consistent with every
    measurement, not proven as the mechanism). The `Checkbox` indicator corner under a slide is taken to be the
    same stroke fault (part 1's probe, which is not checked in). A difference outside the named bounds now fails
    the test.
    The test without the library, "Direct2D alone", exists since 18 December 2026
    (`TestDirect2DAloneDeviceDpiAgainstWorldScaleOnWarp` and `...OnHardware`, suite `Rendering`; receipts archive,
    `W5.13/`). On a bare device context it draws the selected
    tab's border and fill, a `Checkbox` indicator border and a grayscale glyph run, each moved down by 0 to 130
    whole device pixels, and compares each with itself unmoved, shifted by the move: what the library test
    measures (`CompareRigid`). It draws both ways: DPI `s * 96` with the move in DIPs, and 96 DPI under the world
    `[s 0 0 s 0 k]`. What it shows (the receipt is the Release run; in Debug on the merged branch the test passed
    and its tables were not kept):
    - On WARP the named difference is the rasterizer's own. At 150% the tab's border stroke differs from a move of
      58 pixels on (73 of 131 moves), in exactly the pixels 646 to 649 of row 198 that the library test names; at
      125% and 175% it never does, and the fill alone never does. For the tab the two ways draw the same pixels at
      every move, so the paint at device scale is not the origin; for the `Checkbox` indicator they differ at 175%
      in 3 of the 131 moves (57 to 121, 11 pixels).
    - On the hardware adapter the test picks on this machine (AMD Radeon), no stroke differs at any move: the
      named differences are WARP's there. Not measured on the RTX 5080.
    - A grayscale glyph run is rigid at every move with the pixel scale in the world, and is not with the move in
      DIPs (26, 87 and 112 of 131 moves at 125, 150 and 175%, on both adapters): the reason to keep the paint at
      device scale.
    - Not shown: the mechanism (rounding past a power of two) stays consistent with the numbers and unproven. The
      levels are this test's colours (12 for the stroke, 7 with its fill), not the library's "at most 2". The
      `Checkbox` indicator's stroke differs from moves of 4, 10 and 20 pixels at 125, 150 and 175%, where part 1
      measured 4, 31 and 20: the test's indicator at 150% is not at the library's place.
    - What the test asserts, on WARP only, is one-sided: what must be rigid is rigid, and a stroke that differs
      stays within the measured bounds. That it differs is printed and kept in the receipt, since another version
      of WARP may draw it rigid.

    Corrected on 18 December 2026: this plan first asked to compare the two ways with each other, which says
    nothing about the cause (part 1 had measured them identical for a stroke). Widening the device-scale paint to
    `ScrollPanel` content is NOT decided: the developer wanted numbers first. Measured by a worker on 20
    December 2026 (`94fedb7bd`; receipts archive, `W5.13/scrollpanel/`):
    today's library against a prototype that is not committed (the drawn offset rounded to whole device pixels
    and pushed through the device-scale paint), in Release, on WARP and on the RTX 5080 for the embedded host and
    on WARP for the window host. The conductor compared the report's first table with the logs of the receipt and
    corrected the hours it gave; it did not run the measurement again.
    - While it scrolls: with the offset set to each whole device pixel from 0 to 130, the content differs from
      itself moved at 87 to 130 of the 131 offsets at 125, 150 and 175% today (at most 12,289 to 24,548 pixels in
      a frame: the text lands one device row off against its box) and at none at 100%. With the prototype what is
      left is the `Toggle`'s stroke (3 to 7 pixels), 2 pixels of the `TabControl` and colour emoji by at most 4
      levels; on the RTX 5080 nothing at 150 and 175%, and one emoji pixel by one level at 125%.
    - At rest: the wheel's rests (a notch is 40 DIP: 50, 60 and 70 device pixels) are whole device pixels, and
      there today's picture and the prototype's are the same but for emoji levels. A thumb drag and every frame
      of the scroll spring land between pixels: there the prototype moves all the text onto its row, and the
      whole content by up to half a pixel (the rounding), at 100% too. Of the gallery's 20 pictures of its one
      `ScrollPanel` tile, the 10 at 125 and 175% change.
    - Cost: none to see. The median frame is 1.6 to 3.8 ms both ways, a run makes 48,090 allocations both ways,
      and the work counters move by less than 0.1% at 125, 150 and 175%.
    - Application paint code: the three cases the upgrade guide names for a translated ancestor (a bitmap sized
      from the context's DPI, a line snapped with the host's DPI times the world's scale, the world replaced by
      its translation) would draw wrongly in every `ScrollPanel` scrolled away from 0 at 125, 150 and 175%, by
      720 to 13,716 pixels per control; a control that follows the rule draws the same pixels. Today they draw
      rightly in a `ScrollPanel`.
    - Read and not measured: the overlay pass, hit testing and the anchors of popups and of UI Automation must
      take the rounded offset too; a compositor layer is refused under the device-scale paint, so a promoted
      control in scrolled content would fall back to the main surface (`W5.9`).
    - Not measured: the AMD Radeon, the window host on a hardware adapter, 200%, the prototype in Debug, with the
      sanitizer or under the frame verifier. A report-only test, `TestEmbeddedScrollPanelRigidScroll`, keeps
      today's figures: it asserts the rigidity at 100% only, and adds about 25 s to the suite `Embedded`.
    - [x] Decided by the developer on 20 December 2026: "Yes, widen". A `ScrollPanel` draws its scrolled content
      under an offset rounded to whole device pixels, through the device-scale paint.
    - [x] Built by a worker and on this branch since 21 December 2026 (`f8ebbfcbc`).
      - One drawn offset: the logical offset rounded to whole device pixels with the host's paint scale
        (unrounded without a host). The paint and the overlay pass draw under it through the paint at device
        scale; nothing is pushed at offset 0. Hit testing, the pointer mapping, the paint regions of a scroll
        and, through the readers that already took the drawn offset, the `ComboBox`'s popup, the context
        menu, the tooltip, the caret and input method anchors and the UI Automation rectangles on both hosts
        take the same offset. `GetScrollOffset`, the scroll callback and the thumb stay logical.
      - Seen failing first on the library before the change (the worker's kept logs, read by the conductor):
        a panel between device pixels drew its content, a `ComboBox` popup and overlay content off the
        rounded offset (1,543, 3,355 and 941 pixels at 100% for an offset of 10.6 pixels); a pointer on a
        scrolled `Button`'s first drawn row missed it; nested panels did not move rigidly (1,522 and 414
        pixels at 100%, up to 2,634 at 175%; none after, inside a translated ancestor too).
      - `TestEmbeddedScrollPanelRigidScroll` is an assertion at every scale: before, 58 cases failed (111 of
        131 offsets differed at 125%, 117 at 150%, 130 at 175%). After, none differs at 100%; at the other
        scales only colour emoji (at most 4 levels) and a named rest differ: the `Toggle`'s stroke (3 pixels
        by 8 levels at 125%, 4 by 20 at 150%, 7 by 16 at 175%) and two pixels of the `TabControl` at 150%.
      - Three older tests changed on purpose, each made stricter: the scrolled card keeps its text rows at
        every scale (it was asserted at 100% only, and failed at 6 of 8 offsets at 125% and 3 of 8 at 150%);
        the text no longer jumps against its border when a render transform switches on in scrolled content
        (it jumped one row at 125% and at 175%); a `Grid` scrolled 0.4 pixel past a whole pixel has its
        border whole on its own row, the row above being the background.
      - A script of 16 scroll steps at four scales gives the same frames with paint regions as without, on
        both hosts. It passed on the library before the change too: it guards, it shows no fault.
      - The texts: the specification, the rendering specification's sentence on layers (a promoted control
        in scrolled content at 125, 150 and 175% stays in the main surface), the upgrade guide with the
        example of application paint code under a scrolled ancestor, the controls page, one fragment.
      - The worker's runs: `Embedded`, `Rendering`, `Control`, `NewControls`, `Accessibility`, `Animation`
        and `WindowHost` whole in Debug; `Embedded` and `Rendering` whole in Release; its four new tests,
        the crisp geometry group and the native parity test with the sanitizer.
      - Checked by the conductor: the library change, read whole; the changed assertions; the worker's kept
        logs; the quick checks on the merged tip.
      - [x] The conductor's own build and runs (`d4d109dfc`, 21 December 2026, the RTX 5080): the suites
        `Embedded`, `Rendering`, `Animation`, `Control`, `NewControls`, `Grid`, `Tree`, `ComboBox`,
        `Accessibility`, `Tooltip` and `WindowHost` pass whole in Debug and in Release.
      - Deferred to the plan of deferred tests (`T11` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026,
        by the developer's decision ("user visible only"). The runs it names belong to this branch's final proof round.
        Not done: the cost of a scroll frame with the change (the prototype's receipt alone: no cost seen); the
        hardware adapter (the tests of the change run on WARP); the sanitizer.
      - [x] The gallery's pictures before and after the change (a worker, 21 December 2026; receipts archive,
        `W5.13/scrollpanel-gallery-tiles/`): the 94 tiles
        in five themes at 100, 125, 150 and 175% on WARP in Release, each commit captured twice with the
        same pictures (1,880 of 1,880). Ten pictures change, as the measurement predicted: the one
        `ScrollPanel` tile at 125 and at 175% in each theme (2,160 to 4,902 pixels at 125%, 3,455 to
        7,301 at 175%, all in the rows; the scroll bar, the border and the caption are the same pixels).
        Nothing changes at 100 and 150%, nor in any other tile. Seen by the worker and, in two of the
        six kept comparisons, by the conductor: the rows' text is drawn again with other edge pixels and
        one row starts one pixel higher; no row cut or blurred, no border doubled, no gap against the
        scroll bar. Not opened by anyone: the two rainbow themes (figures only).
      - [x] Seen once in the five capture runs of that worker and not explained: `gallery.ps1` stopped at
        "gallery menu popup bitmap capture succeeds" while rendering Dark at 150%, and the same command
        passed at the next run with nothing changed. Other builds were running on the machine. The log is
        kept in the worker's folder. Not assigned; to watch at the gallery's republish.
        - [x] Watched at the republish of 24 December 2026: the publishing run, a second capture of the five themes at
          100% and a capture of the review tiles at 150 and 175% (1,080 tiles) each ended with no failed check. Seen
          once in all, not explained, closed as not seen again.
      - Deferred to the plan of deferred tests (`T34` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026,
        by the developer's decision ("user visible only"). Open, found by the worker: a logical scroll change that
        leaves the drawn offset where it was (a spring step from 10.8 to 11.4 DIP at 100% draws the same 11 pixels)
        still repaints the whole panel. The pixels are proven unchanged; repainting the scroll bar alone needs a finer
        invalidation. Not assigned.
      - Moved to the plan of older faults (`F25`) on 24 December 2026, by the developer's decision on older faults (the
        same pixels and many more differ on `main`). Open: the named rest above (the `Toggle`'s stroke and two pixels
        of the `TabControl` do not move rigidly at 125, 150 and 175%). Not explained; not assigned.
  - **Gate**: gallery captures, made on 18 December 2026 (below). The short review is done (18 December 2026, by
    reading): a test comment said the
    two ways agree on every stroke, corrected. What it found and is kept as stated limits of the Direct2D alone
    test: it would not notice that WARP stops producing the named differences while the library test keeps their
    names; it does not assert that a glyph run moved in DIPs is not rigid, nor that the two ways agree; it writes
    out the library's geometry by hand and uses no library object, so a change of the library's tab or indicator
    geometry goes unnoticed; it draws single primitives over every move from 0 to 130, where the library test
    slides a themed scene to three places. Known and told, kept as stated limits: inside a sliding parent a
    scaled control is antialiased differently; application paint code written before this change draws wrongly under
    a translated ancestor in three cases.
    The captures (receipts archive, `W5.13/gallery-tiles/`): the 93 tiles of the
    sheet at 100, 125, 150 and 175% in the light, dark and high-contrast themes, Release on WARP: 1,116 pictures,
    the hash of each kept and 18 pictures kept. The first version of this plan asked for "every border ... exactly
    one device pixel at full alpha" at the four scales and a recapture of every affected tile; the tests of it
    exist since part 1, the pictures did not. Measured from the pictures, on straight edges of the outline
    `Button`, the `TextField`, the `Checkbox`, the `TabControl`'s panel and tab, the `Grid`'s border and
    separators, the `Tree` and the tile frame: 1, 1, 2 and 2 device pixels (`max(1, round(scale))`,
    `HairlineWidthPx`) in the border's full colour, the four sides and the three themes agreeing. The worker
    measured; the conductor measured the `TextField`, the outline `Button`, the `Tree` and the tile frame again
    with the same result, and looked at five of the kept pictures. Opened by no one: every picture at 100% and the
    tiles outside the sample, whose frame alone was measured. What the pictures show besides:
    - The page transition tile, frozen at half of its time, is in flight and within about a pixel of its end: the
      four edges of its button are partly covered pixels, where a landed primary button's are whole. A connected
      element changes size, which this item's rule exempts. One frame cannot show the gate's "text-to-box offset
      constant in every frame": that stays with the crisp motion tests. No `StackPanel` glide tile exists yet
      (`W5.5`'s gate asks for one).
    - Differences of one level, not visible: between the sides of the `TabControl` panel's border at 125% and 175%
      (`CDCDCD` and `CCCCCC`), and one lighter pixel beside a border in two places.
    - The `Grid` header's line (see "Checks owed across items") shows one pixel at 125% and one of two at 175%.
    - Two faults of the capture itself, entered under "Checks owed across items": one tile differed between two
      runs (not reproduced since), and at 175% a third of the tiles were cut one pixel off (corrected the same
      day; the pictures kept here are from before the correction).
    Not measured: a hardware adapter, rounded corners, focus rings, scrollbar thumbs.
  - **Needs**: nothing. **Size**: S.

- [x] **W10.1 One virtualizer (rest).**
  - **Closed** at the final proof of the night of 23 to 24 December 2026, by the conductor while the developer was
    away, to confirm (`D12` of the plan of deferred tests): the memory series is taken and recorded as measured, `G6`
    is recorded as measured and not reached (`D8`), the menu suites pass, the menu receipt is `T42`, and the
    Implementation record has its row.
  - **Part 1**: the code of every round (list extents for `Tree`, `ComboBox` popup, `Grid` and menu popup), the `FX9`
    receipts and their README under `Measurements/PerformanceAndMotion_2026-11-13/W10.1/`
    ([fragment](https://github.com/RedSalamanders/DxUi/blob/76dfd0b6fe2a54915b5a859657ad56abd69551b5/Changes/2026-12-08-one-virtualizer.md)).
  - **Why**: the gate is measured in part only.
  - **Change**: none planned.
  - **Gate**: the memory series at the proof round; the `G6` judged run (0 missed frames on hardware; on screen, so
    with the developer's agreement); the focus-taking menu suites and a new `FX4` menu receipt; the Implementation
    record row. `G3` counts the library's own allocations ("Library only").
  - **Needs**: nothing. **Size**: S.
  - **`G6`, 23 December 2026**: measured by the judged scroll run of `W0.10` and reached by no way on this machine (0
    to 3 missed frames of about 1,192 in each run, at most 0.25%); recorded as measured, not reached (`D8` of
    `MotionTestGapsFollowUp_2026-12-23.md`). Still owed for this item: the memory series, the focus-taking menu suites
    with a new `FX4` menu receipt, and the Implementation record row.
  - **The memory series, 24 December 2026**: taken by the conductor on `a0fe3fe6a` (Release, the embedded host, no
    window; `./performance-fixtures.ps1 -Fixture FX9 -Variant default|rows-1m|rows-1m-lean -Adapter Hardware|Warp
    -FixtureHost Embedded -Configuration Release`, one run each; the six receipts in the receipts archive,
    `W10.1/memory-series-20261224/`). Read from the trimmed sample of the shown `Grid` (`shown-trimmed`), 100,000 rows
    against 1,000,000 and 1,000,000 lean. The library's tracked bytes: 123,650 against 124,066 (+0.34%) and 124,050
    (+0.32%), the same on both adapters. The heap's live bytes: 16,270,625 against 16,233,393 (-0.23%) and 16,229,519
    (-0.25%) on the RTX 5080; 12,864,579 against 12,847,754 (-0.13%) and 12,876,457 (+0.09%) on WARP. The process's
    private bytes: 79,904,768 against 82,014,208 (+2.64%) and 79,781,888 (-0.15%) on the RTX 5080; 43,036,672 against
    36,446,208 (-15.31%) and 38,490,112 (-10.56%) on WARP. So the 1% clause is met by the tracked bytes and by the
    heap's live bytes, and not by private bytes, which part 1 already found to vary by more than the clause between
    runs of one variant (2.2% over three runs). One run each: the spread of this night is not measured.
  - **The menu suites and the `FX4` receipt**: the focus-taking menu suites pass in the runs of the final proof, `Menu`
    once two of its tests were corrected ("The final proof of this branch", under the checks owed). A new `FX4` menu
    receipt is NOT taken: it shows menus on the desktop, a measurement on screen that the conductor starts only on the
    developer's word. It is `T42` of the plan of deferred tests.

- [x] **W10.3 Asynchronous models (rest).**
  - **Closed** at the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
    checks owed): every row below is ticked. What the item leaves open, and where it is kept, is in the Implementation
    record at the end of this plan.
  - **Part 1**: for the `Grid`: pending and failed rows, placeholders, every reader and UI Automation
    ([fragment](https://github.com/RedSalamanders/DxUi/blob/76dfd0b6fe2a54915b5a859657ad56abd69551b5/Changes/2026-12-11-async-models.md)).
  - **Why**: the `Tree` still answers synchronously, and the gate, documentation and review are open.
  - **Change**:
    - [x] The placeholders' slow pulse ("Slow pulse"): 20 steps a second over a 2,000 ms period. Measured in Release
      on a 1,200 by 800 DIP window: a step costs 1.3 to 2.8 ms of the UI thread (25 to 57 ms a second) on WARP and
      on the hardware adapter. Left open: with a viewport full of pending rows a step presents the whole window and
      costs more than a whole repaint (2.8 against 2.1 ms on WARP); the cause in the window host is not found.
    - [x] The `Tree`: `ITreeRowAvailability`, paint, tooltip, type-ahead, UI Automation, and an expand of a node whose
      children are pending, where the model publishes one row of its own ("Model publishes a row"). Built on 18
      December 2026, addressed by visible index as `ITreeModel` addresses rows, with the `Grid`'s pulse through one
      shared helper; its own tests pass in Debug, nothing else is proven yet. Stated limits: a row's structure and
      content come from one model call (`GetVisibleItem`), so the content of a row that is not ready is ignored, not
      unread; the `Grid`'s held want during a fast scroll is not mirrored; a pulse step already asked can wake the
      `Tree` once after the last pending row left; prepared accessibility rows are not consulted. A review by
      reading (18 December 2026) found the points below. Corrected the same day, each with a test seen failing
      first by its author; the suites `Tree`, `Grid` and `Accessibility` and the `Tree` glide tests of `Embedded`
      pass in Debug on the merged branch (Release and the sanitizer: the author's runs of the new tests only):
      - [x] A model replaced from inside a model call during paint: the end of `Tree::Paint` used the row state
        without asking whether the model was still the same. The paint now asks its guard after the edge fade
        (`TestTreeModelReplacedDuringPaint`: before, a null read ended the process; a new model received a want
        with the old one's span).
      - [x] The chevron of a row that is not ready did not keep the `Tree` ticking (0 ticks from 96 to 144 ms for a
        failed row and for a pending row in its grace): `TestTreeChevronTurnsOnRowsNotReady`.
      - [x] The collapse ghost drew a pending row's bar at full strength during the 150 ms in which the live paint
        shows none (6 bars against 0): it now draws the row as the paint drew it at that instant
        (`TestTreeCollapsePictureDrawsPendingRowsAsDrawn`, suite `Embedded`). Past the grace the test cannot
        catch a wrong opacity: the pulse is at full strength at the instant it compares.
      - [x] The focused row's change of state raised a Name change and an ItemStatus change; it now raises the Name
        change alone, as the `Grid` (decided by the conductor; the row's ItemStatus keeps its value for a client
        that reads it).
      - [x] Three checks that could not fail now can (no content used: `TestTreePendingRowsDrawNoContent`, pending
        rows whose model also fills a text, an icon, a badge and a tooltip draw the pixels of rows with none; the
        pulse per step and not per frame; state changes outside the limit of item changes, with 30 rows changed at
        once), and the three cases without a test have one (the empty want when hidden, a model switch, no pulse
        under reduced motion: `TestTreePendingRowsHiddenSwitchedAndReducedMotion`, which passed at once).
      - [x] Still unable to fail: the check that a press reads a pending row's identity alone. Nothing observable was
        found that a press reading the row's content would change (the counter of content reads covers paint, tooltip
        and type-ahead only). Stated on 23 December 2026 (`eee6d66a4`): the test's message and its comment say it is a
        guard and not a proof, and what would make it one (a counter that covers the press path, or a model call that
        gives a row's content apart from its identity). Nothing observable was found that proves it today. `Tree`
        passes in the conductor's run on `4eaa40e8c`, in Debug.
      - [x] The cost of an arrival for assistive technology. First correction (18 December 2026): an arrival marked
        the `Tree`'s name only when it met the rows in view. The `Grid`'s review then showed that this left rows
        out of view published with their old state: the `Tree`'s record holds every visible row of the model, not
        the viewport's, and no mark means no publication. Second correction, the same day: every arrival marks the
        name, and only an arrival that meets the rows in view (or any arrival during a glide) repaints, with a
        declared invalidation (`TestAccessibilityTreeArrivalMarksItsNameAndRepaintsOnlyInView`: a row that arrived
        out of view is read with its text through the `Tree`'s child navigation, with 1 mark, no whole build and
        no invalidation; before, it was still published as pending).
      - [x] A tooltip shown for a ready row outlived the row's content when the model took it back to pending, in
        the `Tree` and in the `Grid`, until the pointer moved or 5,000 ms passed; the `Grid`'s keyboard
        inspection of the focused cell stayed until the user dismissed it. Corrected (18 December 2026): a notice
        whose range holds the hovered row begins the tooltip's hide, and in the `Grid` a notice whose range holds
        the focused row ends an open inspection; the tooltip comes back at the next pointer move
        (`TestGridTooltipEndsWhenItsRowLeavesReady`, `TestGridInspectionEndsWhenTheFocusedRowLeavesReady`,
        `TestTreeTooltipEndsWhenItsRowLeavesReady`, each seen failing first by its author). Stated limits: a
        notice reads no row state, so one that names the hovered row hides its tooltip even when that row did not
        change; to find the focused row the `Grid` asks its model for the row's index from its id
        (`FindRowByStableId`), only while an inspection is open on the focused `Grid`.
      - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
        checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and under
        the sanitizer.
    - [x] The `FX9` gate: a model delaying every range, 0 owner-thread waits, at most 1 re-request per arrival.
      Built on 18 December 2026 as a receipt-only variant `async` of `FX9` (new phases would have changed the
      default run): the default scene over `Grid` and `Tree` models that are also row availabilities and deliver
      each range asked for 6 steps later (50 ms at 120 Hz), on the owner thread, with the request's generation.
      The gate is `TestFx9AsyncRowsGate` (suite `Embedded`; alone `--test-fx9-async-rows`); the receipt is in the
      receipts archive (`FX9`), the definitions, numbers and negative controls in its
      `W10.3/README.md`. No library code changed.
      The two phrases are defined by no plan and no specification; they are measured as this task defined them.
      "0 owner-thread waits": the `Grid` reads no cell and no row style of a row not delivered, no `Tree` step
      reads the content of more rows than its model answered Ready, and every model call is on the owner thread.
      "At most 1 re-request per arrival": a non-empty request that no Pending row outside the last want explains
      is a re-request, and no step may hold more of them than arrivals.
      Measured on WARP: `Grid` 135 requests (134 the scroll's, 0 re-requests, 1 empty at the final hide) and 134
      arrivals; `Tree` 124 (123, 0, 1) and 122 arrivals; no arrival refused; 0 content reads of rows not delivered;
      0 calls off the owner thread.
      Run on the part 2 branch in Debug and Release: the gate passes with the same counts (19 s and 2 s). The
      worker ran it under the sanitizer as well, with the same requests and arrivals.
      Limits: with 0 re-requests the second clause is met without being exercised by the run (a scripted list
      shows the check can fail); a model that answers from inside `RequestRows` passes both gates; the rows arrive
      inside the 150 ms grace, so no placeholder is drawn in this run; `G6` and hardware are not measured; no
      library counter of a blocked owner thread exists.
    - [x] The design system preview and the gallery captures of the
      placeholders (`Grid::PlaceholderOpacity` (`src/Controls/DxUi.Grid.cpp:5022`)) (light, dark and High Contrast, and
      a failed row). The specification, the usage documentation and the upgrade notes were written in part 1.
      Done on 18 December 2026. Two gallery tiles, `Grid / Rows still loading` and `Tree / Rows that load later`
      (two ready rows, two pending rows, one failed row), captured by `gallery.ps1` in Release on WARP at 100, 150
      and 200% in the light, dark and high-contrast themes; the receipt is in the
      receipts archive (`W10.3/gallery-tiles`). The capture stops the host's clock
      (first paint at 1,000 ms, picture at 1,150 ms, the first instant the bars show). The gallery's themes reduce
      motion, so the pictures show the steady bar: the pulse's trough is not pictured and stays with the tests.
      The worker's comparison of the whole sheet at 100% in five themes: 455 of 465 tiles identical to the base,
      the 10 new ones missing there. Captured again on the part 2 branch with the same command: 18 of 18 tiles
      identical to the receipt. The `Grid` and `Tree` design system previews show a pending and a failed
      row (static; their colours follow `ResolveGridPlaceholderVisualStyle`, compared by reading). The published
      gallery sheet under `docs` gains the two tiles at its next republication, not done here. Debug and the
      sanitizer were not captured.
      - [x] Seen in the pictures (six looked at, at 200%): a failed row differs from a pending one by colour or
        brightness only. Light: bar `EEC8C8` against `E3E3E3`. Dark: `4E4244` against `393A3C`, hard to tell
        apart. High Contrast: outline `FFFFFF` against `707070`. The specification states exactly that
        (`errorText` at 20 %, an `errorText` outline in High Contrast); the failed text of part 1 reaches UI
        Automation, not the picture. Decided by the developer on 18 December 2026 ("Yes, show the text"): a failed
        row draws its failed text ("Unavailable", or the application's translation) in the error colour, in the
        `Grid` and in the `Tree`. Built on 19 December 2026. The conductor's run the same day, in Debug: the suites
        `Grid`, `Tree`, `Accessibility` and `Theme` pass whole, and so does the `FX9` asynchronous rows gate.
        - What a failed row draws: its failed text and no bar. The `Grid` draws one text for the row, from the
          leading edge of the visible columns, inset as a cell's content, on one line ended by an ellipsis, and no
          column separator in that row (the text crosses the cells). The `Tree` draws it at the label's place. A
          right-to-left flow starts it at the right. The row's fill, selection, hover and focus stay.
        - The colour (`ResolveFailedRowTextColor`): `errorText` on a normal row; the row's own text on a selected
          row, and wherever `errorText` would not reach 4.5 to 1 over the row's fill. That fallback was needed:
          in the light theme the `Grid`'s hovered row gives `BF0000` over `B4D6F0`, 4.27 to 1, and draws the
          row's text. `TestFailedRowTextContrast` computes the 18 cases (two controls, three themes, normal,
          hovered and selected row): the lowest is 5.46 to 1 (the `Tree`'s hovered row in the light theme).
        - Timing and cost: the text is drawn from the first paint (no 150 ms grace) and never pulses; the
          `Grid`'s waiting episode now counts pending rows only, so a view of failed rows asks for no frame (a
          pending row that comes later starts a fresh grace). One text layout per control, renewed when the text,
          the format, the DPI or the height changes; no model call added, a failed row's content is still never
          read. 0 allocations and 0 layouts per frame shown in Release and under the sanitizer; in Debug the test
          requires no more than a view of pending rows allocates.
        - Tests, by the author, each seen failing on a build without the change: `TestGridFailedRowDrawsItsText`
          and `TestTreeFailedRowDrawsItsText` (pixels at 96 and 144 DPI in three themes: the text's place and
          colour, no text in a pending row, a custom text, an ellipsis, right to left),
          `TestFailedRowTextContrast`, `TestGridFailedRowsCostNothingPerFrame`,
          `TestTreeFailedRowsCostNothingPerFrame`. Its runs: the five tests in Debug, Release and under the
          sanitizer; the suites `Grid`, `Tree`, `Accessibility` and `Theme` whole in Debug; the `FX9` rows gate.
        - Pictures: the two tiles captured again (receipt under `W10.3/gallery-tiles`, two captures identical;
          on the whole sheet at 100% only those two tiles differ). The conductor opened three at 200%: "Unavailable"
          in dark red on the light `Grid`, in pink on the dark one, in white beside the hollow pills of the
          high-contrast `Tree`. In High Contrast the failed row is told apart by the word, not by a colour.
        - Left as it is: the debug visual states of a failed row still report the bar's colours (the
          specification says so); the default text "Unavailable" is written twice in the sources (the paint's and
          UI Automation's). Not explained: at 100%, in the light and dark `Tree` tiles, one pixel column at the
          failed row's height changed by one level (`FAFAFA` to `FBFBFB`); the receipt records it.
    - [x] A text of its own for a FAILED row ("Add failed text", decided by the developer on 13 December 2026): a new
      public `Grid::SetFailedStateText` beside `SetPendingStateText` (default "Unavailable"), used as a failed row's
      UI Automation name and its cells' status. Built in part 1 (13 December 2026). The focused row announces its
      name when it changes between two publications and it was not ready in at least one of them (pending to
      failed, failed to pending, failed to ready, pending to ready); nothing else is raised. A ready row that
      becomes pending or failed while focused: tested for the `Grid` on 18 December 2026 (in the review below),
      not for the `Tree`.
    - [x] An independent review. The `Tree`'s part was reviewed by reading on 18 December 2026 (the points above).
      The `Grid`'s part, built in part 1, was reviewed by reading on the same day (nothing built or run). Sound by
      that reading: every reader of a cell is guarded by the row's state, the copy refusal, the thread and
      generation refusals, the end of the pulse, and a `Grid` with a plain model pays one null test per reader. Its
      findings, each confirmed in the code by the conductor unless said otherwise. The ticked ones were corrected
      on 18 December 2026, each with a test seen failing first by its author unless said otherwise (the conductor
      read the failing lines in the author's logs). The suites `Tree`, `Grid` and `Accessibility` pass whole in
      Debug on the part 2 branch, the nine new tests among them by name, and the `FX9` rows gate passes again in
      Debug and Release with the counts it had before the corrections; Release and the sanitizer for the new
      tests: the author's runs only:
      - [x] An arrival in view cost a whole accessibility build: `Grid::InvalidateArrivedRows`
        (`src/Controls/DxUi.Grid.cpp:6918`) invalidated each arrived row without declaring it, so the host noted an
        undeclared invalidation and the name mark made after it never took the incremental path. Each repaint is now
        declared (`TestAccessibilityGridArrivalInViewIsPublishedIncrementally`; before: 1 mark, 1 whole build, no
        incremental publication, 3 undeclared invalidations).
      - [x] Rows the `Grid` publishes outside the view (selected rows, rows a client asked for) kept their old
        state after an arrival, an eviction or a failure out of view: no mark, so no publication. Every accepted
        notice of at least one row now marks the `Grid`'s name, in view or not; out of view it still repaints
        nothing (`TestAccessibilityGridArrivalOutOfViewPublishesTheSelectedRow`). The cost, as the author states it
        and not measured: one incremental publication of the `Grid`'s record per publication with a mark, which
        reads again the ready cells of the rows in view, of the selected rows and of the rows a client asked for.
        A narrower rule would need a model call from the notice.
      - [x] A `Grid` that left its host with a want outstanding called its model (`RequestRows` with a count of
        0), at a host teardown too (`Grid::PropagateHost`). The specification stated that empty want; the header
        keeps the model's lifetime with the caller until the control is destroyed. An application that destroyed
        its model before its window was then called on freed memory, the kind of call part 1 removed from the
        `Grid`'s pointer leave. The `Tree` sent its empty want from `Tree::OnHidden` only, not at a removal.
        Decided by the developer on 18 December 2026 ("Only when hidden"): the empty want is sent only when the
        control is hidden. A removal, a move to another host and a host teardown call nothing, and the model keeps
        the last want until the control asks again.
        - Done: `Grid::PropagateHost` forgets the want, the held want, the placeholder episode, the pulse and the
          placeholder rectangles, and calls nothing. `Tree::PropagateHost`, which reset nothing, does the same: a
          `Tree` taken out of its host and put back never asked again, because the want it kept covered the rows in
          view, and its pulse wake pointed at rectangles of the earlier layout.
        - Tests, run by the author of the change: a removal reaches no model (the `Grid`'s check failed before the
          change; the `Tree`'s passed already); a host `Detach`, a host destruction and a window that closes with
          a want outstanding reach no model that the test marked gone (they pass with the change; the `Grid`'s
          were not run apart on the earlier code); attached again and painted, the control sends one new want with
          the current generation (the `Tree`'s check failed before the change). A hidden control still sends one
          empty want, once (existing tests, unchanged).
        - Not tested apart: a move to another host. It takes the same path as the removal.
        - The specification, `docs/controls.md` and the header comments of both `RequestRows` say it.
        - On the part 2 branch with this change, the pulse correction and the texts: the suites `Grid`, `Tree` and
          `Accessibility` pass whole in Debug, and the `FX9` rows gate passes in Debug and Release with the counts
          it had (`Grid` 135 requests of which 1 empty and 0 re-requests, 134 arrivals; `Tree` 124 requests of
          which 1 empty and 0 re-requests, 122 arrivals; 0 content reads of rows not delivered). Release and the
          sanitizer for the new checks: the author's runs only.
      - [x] The want is not bounded across collapsed groups: it runs from the first to the last row in view in
        model order, plus the overscan, so a large collapsed group between two groups in view is asked whole. The
        specification promises the rows in view and one viewport on each side. Decided by the developer on 18
        December 2026 ("Yes, keep one range"): the request stays one range and the code does not change; a request
        of several ranges would change the `RequestRows` contract. Written on 18 December 2026: the
        specification (the `Grid`'s Requests paragraph), `docs/controls.md` (with an example) and the header
        comment of `IGridRowAvailability::RequestRows` state the limit (the range runs from the first to the last
        row in view in model order, so the rows of a collapsed group between two groups in view are inside it) and
        tell a model that it may load a want in the order it likes and answer in several calls. They also state
        what the condition that sends a want does: the `Grid` does not ask again for a pending row inside its last
        want (read in the code; no test of its own). The `Tree`'s paragraph says that its wants count visible rows,
        so the children of a collapsed node are never inside one.
      - [x] A focused ready row that goes back to pending or fails announces its new name ("Loading",
        "Unavailable"), then its full name again when it returns: an eviction speaks twice for content that did
        not change. Kept as it is (decided by the conductor: the name says what the screen shows), now tested for
        the `Grid` (`TestAccessibilityFocusedReadyGridRowAnnouncesItsEviction`: ready, pending, ready, failed,
        ready, one Name change at each step; it passed at once) and stated in `docs/controls.md` for both controls
        and in the accessibility specification.
      - [x] The documentation told a model to answer "with the generation the request carried": a model that
        answers an older request after the data changed is refused, and its rows stay drawn as placeholders. Shown
        by `TestGridAnswerUnderAnOlderGenerationLeavesPlaceholders` (the answer under the older generation returns
        false and repaints nothing; the same answer under `GetRowRequestGeneration()` draws the rows). The
        behaviour is kept; `docs/controls.md` and the header comments now tell a model to answer with the
        generation of the control's latest request, and the header says what a notice does.
      - [x] The accessibility's row state cursor trusted a run longer than it asked for: under a model that
        over-reports a run, a selected ready row far below the view was published as "Loading". It now cuts the run
        to the count asked, as the paint's cursor does
        (`TestAccessibilityGridRowStateCursorClampsAnOverReportedRun`).
      - Moved to the plan of older faults (`F13`) on 23 December 2026, by the developer's decision on older faults. A
        held want whose scroll offset no longer matches asks a wake already past until the next paint
        (`Grid::AdvanceRowAvailability`). Read again by the author of the corrections, not shown by a test (it needs a
        fast scroll fixture), not changed.
      - [x] The pulse step's repaint was not declared (found on 18 December 2026 by reading the code):
        `Grid::AdvanceRowAvailability` and the `Tree`'s same step gave their declaration
        `ReportsOwnAccessibilityChanges(*this)`, which is false for both controls, while their comment says that
        each invalidation is a declared one. Corrected: both steps declare their repaint.
        `TestAccessibilityGridPulseStepIsADeclaredRepaint` and `TestAccessibilityTreePulseStepIsADeclaredRepaint`
        run two pulse steps while a client listens, with a publication after each: before the correction 6
        undeclared invalidations per step in the `Grid` and 14 in the `Tree`; after it, none. The whole build
        expected from the reading was not seen: the tests counted 0 whole builds before the correction too, so the
        correction makes the code agree with its comment and its counter, and no saving was measured. Both tests
        ran by name in the conductor's Debug run of the suite `Accessibility`: 0 undeclared invalidations and 0
        whole builds at each of the two steps, in both controls.
      - [x] `Grid::InvalidateHoverRows` gives the same declaration (`ReportsOwnAccessibilityChanges(*this)`) for
        a hover move over rows. Read, not tested, not changed. To show with a test of the same kind, then decide.
        - Since `W5.4` it carries more (read on 21 December 2026): every frame of the `Grid`'s row hover fade
          and of its selection fade repaints through it (`Grid::Tick`), so with a client listening each of
          those frames is an undeclared repaint. What that costs was measured on the rows' glide before its
          correction: 43 whole publications for 44 undeclared repaints (the pulse steps, above, had shown no
          whole build). To do: the same test over a hover fade and a selection fade, then the same
          declaration for an exact `Grid`; the same question for the `Tree`'s fades.
          - [x] A worker measured it and wrote the declaration on 21 December 2026; on this branch since
            the same day (`60700e35e`, `97e30e80b`). Its first Debug figures with a client listening
            (its logs read by the
            conductor): over the frames of a hover fade 6 undeclared repaints before and 0 after; over
            those of a selection fade 4 before and 0 after; no whole build in either (as the pulse
            steps, unlike the glide). The hover move's own step: 2 undeclared before, 0 after. The
            selection change's own step keeps 1 undeclared repaint and 1 whole build: the selection
            itself, not touched. The five callers of `Grid::InvalidateHoverRows` repaint only (a fade
            frame, a pointer move, a fill that lands, a fade's end, the pointer leaving); the
            declaration is for an exact `Grid`, one to each invalidation (two rows, two invalidations).
          - [x] FAULT in its two tests, found by the conductor in the code: they pump messages under a
            test clock that does not own the host's wakes, so a wake at the real time lands the fade at
            once. The fades measured had 2, 3 and 4 frames (about 14 expected), the count changed
            between two runs, and under load a test can fail with one frame. The figures above stand
            for the frames that ran. Sent back to the worker the same day: the test clock owns the
            wakes, the same count three times, the fade measured whole.
          - [x] Corrected by the worker (its log read by the conductor): with the test clock owning the
            wakes each fade has 14 frames, the same in three Debug runs of each test, with 0 undeclared
            repaints and 0 whole builds over them; a test now requires at least 10 frames. The count
            before the declaration was not measured over a whole fade. The worker's suites:
            `Accessibility` and `Grid` in Debug, `Accessibility` in Release before the tests' correction.
          - [x] Not done: the conductor's own build and runs (the next round); the suite `Grid` in
            Release; the sanitizer.
            - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch",
              under the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in
              Release and under the sanitizer.
          - [x] The `Tree`, read by the worker and checked by the conductor in the code: the frames of
            its hover and selection fades repaint through `Tree::InvalidateHoverRows`, which declares
            each invalidation, for a derived class too. Nothing to correct; no test of this kind runs
            a `Tree` fade.
      - [x] The specification still said that the `Tree` has no asynchronous rows: corrected.
  - **Gate**: as in part 1: `FX9` with a model delaying every range: 0 owner-thread waits; at most 1 re-request per
    arrival; harness gallery capture of the placeholder state in light, dark and High Contrast.
  - **Needs**: nothing new. **Size**: M.

### Checks owed across items

- [x] `TestAccessibilityIncrementalNoFrameHoldsNoDeferral` failed once, in the conductor's Debug run of the suite
  `Accessibility` on 21 December 2026 (`81e23a405`): "the second move within 100 ms on a presenting window is
  deferred", with 0 deferred. The test depends on real time (two moves with a message pump between them must fall
  within 100 ms) and three other folders were building; the count is taken before the test reaches the code that commit
  changed. The suite stops at its first failure, so the rest of it did not run in Debug on that commit. To run again in
  the next round; if it fails again, to look at. The suite passed in Release in the same round. Reconciled on 23
  December 2026: it passed in the next Debug round, and `Accessibility` has passed in every round since.
- [x] `TestWindowHostKeyboardMessageKeepsActivationCharactersWithTheirOwner` (suite `WindowHost`) failed once in
  Release in a worker's run of the whole suite on 21 December 2026 ("the current text owner inserts its own
  Return/Space once at the retained selection"), the second test of the suite, before any layer test. It passed
  alone and in a second whole run. Not looked at: load, or real keyboard input during the run, is suspected.
  To read in the next rounds.
  It passed in the proof round of 22 December 2026 on the tip `b8b32e3aa` with no worker building: `WindowHost` whole
  in Debug, in Release and under the sanitizer.
- [x] The conductor's round of 21 December 2026 on `b703e7b3c` (suites `Grid`, `Accessibility`, `Animation`,
  `Control`, `NewControls`, `Rendering`, `WindowHost`, `Tree`, `Embedded`): Debug, all nine pass, so
  `TestAccessibilityIncrementalNoFrameHoldsNoDeferral` above passed this time. Release, eight pass and
  `Rendering` FAILED once, in the retained text layouts test ("no string still on screen is released by a
  region paint beside it"), for a RichTextEditor viewport beside a repainting neighbour on a window host:
  region releases 0 and re-misses 0, but misses 3 and text layouts created 3 (0 with the region release off),
  with 290 region frames and 1 whole frame instead of 300 and 0. The machine was at full load (nine workers
  building); the same suite passed in Release in the round before. Not looked at: load is suspected (a whole
  frame came in between), not shown. To run again on a quiet machine in the proof round; if it fails again,
  to look at. The suite stops at its first failure, so the rest of `Rendering` did not run in Release.
  In the proof round of 22 December 2026 (tip `b8b32e3aa`, no worker building) `Rendering` passed whole in Debug and in
  Release: the failure did not come back.
- [x] `TestRichCodeBlockVisibleRangeOfTheLargestLayouts` (suite `EditorControls`, Debug) ran into the 300 s watchdog
  once in a worker's run on 21 December 2026 under the same load, and took 350 s with a longer limit;
  `TestRichTextNativeFileDropInsertion` failed once there too (its child process outlived its wait) and passed alone.
  Neither is in code that worker changed. To run again on a quiet machine in the proof round. The first ran into the
  watchdog three more times in two other workers' runs that night, once started ALONE while other workers were
  building, and took 246 s in a run that passed: it sits too close to its limit on a loaded machine. If it takes more
  than about 100 s on a quiet one, the test is to make lighter, not the limit longer. In the proof round of 22 December
  2026 (tip `b8b32e3aa`, no worker building, the round's thirteen suites started together) `EditorControls` passed
  whole in Debug and in Release: the first test took 179.5 s in Debug and 81.8 s in Release, and the file drop test
  passed in both. By the rule above the first is to make lighter: not done. Made lighter on 23 December 2026
  (`f29e1e446`). The time went to the line-by-line reference, which read every line's caret box again for every window:
  about 850 million hit tests, 147.9 s of a 155.8 s run by the worker's timing. It now reads each box once per layout
  and keeps it; the documents, the windows and the checks are the same, with one check more (the kept boxes are the
  layout's own). By the worker's logs the test takes 8.9 s in Debug (211.1 s before, the same hour), 23.9 s under the
  sanitizer and 8.3 s in Release; in the conductor's run on `4eaa40e8c`, in Debug, `EditorControls` passes whole and
  the test takes 9.2 s. A fault put into `PreparedLayout::TryVisibleRange` (`>=` for `>` in the first-line test) makes
  it fail by name.
- [x] Three more tests failed once each in workers' runs of 21 December 2026 under the same load, then passed
  alone and in a second whole run: `TestFramePacingIdleArmsNothing` (suite `WindowHost`, Debug: 1 pacer wake with
  nothing armed, the gate is 0), `TestVideoMemoryRestorePresentsAWholeFrame` (suite `WindowHost`, Release: "the
  frame presented at the restore is whole and equals the image before the minimize"), and the first
  failure-policy child of the suite `Foundation` (`allocation-0`, which uses no control, left a hang dump after
  about 30 s where it takes about 0.3 s). None is in code those workers changed. To run again on a quiet machine
  in the proof round; the pacer wake is the one to look at first if it fails again, since its gate is an exact
  count.
  All three passed in the proof round of 22 December 2026 (tip `b8b32e3aa`, no worker building): `WindowHost` and
  `Foundation` whole in Debug and in Release, `WindowHost` under the sanitizer too.
- [x] The tooling test "public v2 boundary runner binds and canonicalizes Default"
  (`Tools/tests/Test-PerformanceProfiling.ps1`, a fixture with a stand-in runner) failed once, in the tooling
  run of the same round (167 of 168), while two workers were building. It passed in the four rounds before on
  the same day, and no script under `Tools` changed between them. The round keeps only the result lines, so
  its message is not known. To run again with the next round's tooling; if it fails again, to look at.
  It passed in the tooling run of the proof round of 22 December 2026 (`PerformanceProfiling`: 168 of 168).
- [x] The focus-taking suites `Menu`, `NativeTextInput`, `MenuResources` and `MenuResourceScaling`, run on a desktop
  on 14 December 2026 on the changes of part 1: all four pass, `Menu` whole (142 tests, the two `W5.7` menu tests
  among them). The first runs of `Menu` found the popup window fault recorded below and an out-of-date picture
  baseline: `menu_popup_acrylic_light.png` still held the shadow margin that `W5.12` removed. It was rewritten (128
  by 128 pixels, from 148 by 150) and looked at: the same rows at the same places, without the drawn shadow.
- [x] The focus-taking suite `MenuTextLayoutResources` had not run on the changes of part 1. Run by the conductor
  on 19 December 2026 with the developer's agreement, in Debug, on this branch (`c83faf076`): it passes whole, 0
  capability skips. Not run in Release.
- [x] Pictures the documentation of part 1 still lacks (none was generated): `Grid` and `Tree` edge fades, the DWM
  menu backdrop and the live `ComboBox` blur, hairlines at 150 and 175%, and frozen-progress frames of a page
  transition and of a `StackPanel` glide.
  - Two of them exist since: the frozen frames of a page transition and of a `StackPanel` glide are the tiles `PageHost
    / Transition` and `StackPanel / Mid glide`. The `Grid`'s and the `Tree`'s edge fades, and a look at the hairlines
    at 150 and 175%, are with a worker since the night of 23 December 2026, with the half-way pictures of this plan's
    own motions; that worker is to say whether the gallery's capture (a window's own bitmap, never the desktop) can
    show the DWM menu backdrop and a live blur at all.
  - [x] Made by that worker and picked in the night of 23 to 24 December 2026, six commits (`cc920ea11`, `b053cb40e`,
    `6109b20cd`, `ca5f29456`, `844aae42f`, `28a4ee264`), one file (`Tests/Controls/DxUi.Tests.Gallery.cpp`), nothing
    under `src` or `include`. Eight tiles, placed after all the others: `ComboBox / Hover (half way)`, `ComboBox / List
    highlight (half way)`, `TagPicker / Focus frame (half way)`, `Tree / Row hover (half way)`, `Tree / Selection (half
    way)`, `Grid / Row hover (half way)`, `Tree / Edge fades` and `Grid / Edge fades`. Each is captured in a window of
    its own whose theme plays full motion, its clock stopped and the motion held at half by the motion probe; a pointer
    move goes through the host's own message handling (no real input, and the pointer is not moved). In High Contrast
    the six motions show the landed look, as decided; in the two rainbow themes the list highlight, the `Tree`'s
    selection and the `Grid`'s hover show the landed look too, as the code lands them there, although the caption says
    "half way". Two tests in `Rendering`: `TestGalleryFrozenMotionTiles` (Light and High Contrast, 100 and 150%: two
    captures equal in every pixel; in Light each named place strictly between its two ends, in High Contrast equal to
    the end) and `TestGalleryEdgeFadeTiles`. Read by the conductor in the worker's logs: with the probe's hold taken
    out the first test fails by name (the held colour is the start colour in every Light tile); both pass in Debug and
    in Release; two Release captures of every tile at 100, 150 and 175% are identical (540 of 540 at each scale). The
    conductor looked at the eight tiles in the five themes at 150% and read the helper that shows the window and moves
    the pointer. Not done: no fault was tried for the edge fade test; the tests do not cover Dark or the rainbow
    themes; the `Tree` selection's text colours were looked at, not tested (`T39` of
    `MotionTestGapsFollowUp_2026-12-23.md`). Not made: the pictures of the `Grid`'s selection, of a tab's page fade, of
    a tooltip's fade and of the `Grid`'s rows glide (`T38`). The published pictures come with the gallery's republish.
    The conductor's own run on `a0fe3fe6a` (this branch with `main` merged) in Debug in the night of 23 to 24 December
    2026 passes: the seven quick checks and all nineteen suites that take no focus, the whole embedded program among
    them. Release and the sanitizer: the final round, on the same tip.
  - The hairlines at 150 and 175%, looked at by the worker in Light (the `Grid`, the `TabControl`, the single-line
    `TextField`): whole and not blurred, each two device pixels thick at both scales (a line of 1 DIP is 1.5 and 1.75
    device pixels). One row separator of `Grid / Cell variants` at 175% reads two close greys where the bottom edge
    fade begins. The border of the read-only `TextField / Focused` tile is soft at 175%: by the worker's reading the
    gallery lays that tile's bitmap at a place that is not a whole pixel, and the field painted directly on the sheet
    is sharp (`T40`).
  - The DWM menu backdrop and a live blur behind a native popup cannot be shown by the gallery: its capture reads the
    host's own back buffer before presentation, and the desktop compositor draws that backdrop afterwards (read in the
    source by the worker, not tried). A `ComboBox` list's blur inside its own view is painted by the library and is
    shown by the existing tile `ComboBox / Acrylic open over text`.
  - Seen in the pictures. Light, the list highlight half way: the rows' text passes through a mid grey on a mid blue
    for the time of the motion (black turning white while the fill turns blue); decided by the conductor that night,
    while the developer was away, to confirm: kept as built (`D11` of `MotionTestGapsFollowUp_2026-12-23.md`). Rainbow
    dark, an open list: the selected row that is no longer the highlighted one is black text on a dark slate. Light,
    `Grid / Cell variants`: in the selected row of a `Grid` without the focus the badge is a black pill with dark blue
    text. Both were traced by a second reader, by reading: the same expressions on `main`, older; logged in the plan of
    older faults (`F23`, `F24`).
- [x] The window-host motion catalog outgrows the time a test may take. The suite `Animation` runs every row of
  the control motion catalog on a real window host in three tests, one per theme
  (`TestControlMotionCatalogOnWindowHostLight`, `Dark`, `HighContrast`), and the runner ends a test after 300 s.
  The conductor's runs of 19 December 2026, other builds running: in Debug 208, 216 and 163 s with 43 rows, then
  269, 275 and 166 s with 47 rows; in Release 216, 225 and 166 s with 47 rows (so the time is not the
  compiler's: about 4.5 to 6 s a row); and once, in Debug with 47 rows, the Light test was ended at 300 s two
  rows from its end, no check having failed. A test ended so ends the program: the 150 tests registered after
  it did not run. The catalog has 49 rows now and gains rows with every control given motion.
  - [x] Split by a worker and on this branch (19 December 2026): each theme runs in four tests
    (`TestControlMotionCatalogOnWindowHostLight1of4` and its eleven siblings), a row belonging to the part of
    its index in the catalog modulo four, so a new row needs no edit. Every check of every row runs as before
    on a real window host. `TestControlMotionCatalogOnWindowHostPartsCoverEveryRowOnce` makes no window and
    fails when a theme's parts miss a row or hold one twice (seen failing with one part's modulus altered).
    The limit is not raised. Test code, one passage in `Specs/Testing/Testing_Validation.md` and a fragment.
    - Where a row's time goes (measured by the worker, not kept in the code): 85 to 97% is the wait for the
      swap chain's frame credit, about 5 ms a frame over 605 to 866 frames a row; making and showing the
      window costs about 10 ms. Nothing was cut: that wait is what makes the frame a paced frame of the host.
    - The worker's runs, suite `Animation` whole: the twelve parts took 38 to 80 s in Debug, 33 to 59 s in
      Release and 39 to 74 s with the sanitizer (48, 47 and 47 rows in Light, Dark and High Contrast).
    - Not looked for: a few rows spend 2 to 4 s of a Debug run in the message drain (`Grid` sort glyph, the
      `PageIndicator` and `TabControl` focus rings).
    - [x] The conductor's run of the suite `Animation` with the split (`68d518095`, 19 December 2026): it
      passes whole in Debug and in Release. The cover test reports 48, 47 and 47 rows in parts of 12, 12, 12,
      12 (Light) and 12, 11, 12, 12 (Dark, High Contrast), and every part reports 0 failed. The format check
      and the motion core check pass. Not run by the conductor: the sanitizer.
  - [x] The suite `Animation` whole in Debug on this branch: it passed in the conductor's next round
    (`8d52a292d`, 49 rows, 19 December 2026), the three tests taking 218, 222 and 204 s in Debug and 217, 223
    and 172 s in Release. So the tests registered after them, which the stopped run had not reached, ran in
    Debug on the code of the host correction and of the tab reorder glide too. The margin is what it was.
  - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
    checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and under the
    sanitizer.
- Deferred to the plan of deferred tests (`T31` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026, by the
  developer's decision ("user visible only"). Tests seen failing once under load:
  `TestButtonPreparedIconTextLayoutMatchesDrawTextW`, `TestPresentationModeComparisonOnHardware`,
  `TestVideoMemoryIdleWhileUnseen`, the UI Automation client start timeout, and
  `TestPointerPacingInputToPresentOnHardware` (14 December 2026, Debug, while a second build ran: 4 presents for 3440
  moves; it passed alone on the same commit). Two window parity seeds of the script `render-effects`, `0x5EED102F` (2
  pixels of one level) and `0x5EED1070` (985 pixels), failed once on 18 December 2026 while four seed runners ran at
  once and pass alone: a pixel difference that depends on load is not explained.
- [x] `TestRoundTrips` (suite `Embedded`, `Tests/Embedded/Embedded.Tests.BorrowedScheduler.h`) fails since `main` was
  merged into this branch on 19 December 2026: the largest paste an editor takes (243,423 characters) makes one
  scheduler item and one round trip, where the test asks for two and two ("the rest of the parse, then the rest of the
  build"). It fails on `main` itself (`c1235ddbb`): a worker ran it alone on 20 December 2026, five times in Debug and
  five in Release on `main` and five in Debug on this branch (`9df66893f`), 15 failures of 15 with the same figures.
  The `main` commit `73f4a9d27` (18 December 2026) raised the document's limit from 65,536 to 262,144 units and left
  the test as it was; the test derives its paste from the limit, so the paste grew from 46,815 characters (2 round
  trips and 2 items in every run of the conductor and of two workers up to 19 December, read in their logs) to 243,423.
  Read in the code by that worker: the owner's first slice is bounded by a count (4,096 work units), not by the clock,
  so the machine's speed does not decide the result. Not established: why no second item follows (its guess: the
  Markdown parse of that text is refused for capacity, 32,768 node records, so no build is needed). Reconciled on 23
  December 2026: `main` corrected it and the `Embedded` program passes whole (`e25224f22`).
  - Corrected on 20 December 2026: this entry first said that two workers had seen the suite pass whole on the
    merged code and that the result might depend on load. Their logs show the paste of 46,815 characters: their
    runs were on code from before the merge.
  - What it hides: the suite stops at its first failing test, and in the program's default run about 440 test
    calls follow this group. None of them has run on the merged code in a whole run of the suite (the
    conductor's round on `9df66893f` stopped there, as a worker's two runs did).
  - [x] A worker corrected the test on 20 December 2026 (tests only) and ran the suite whole. Its correction is
    NOT on this branch: `main` corrected the same test the same day (below), and `main`'s version is kept.
    What the worker found, on the code before that merge:
    - The paste of 46,815 characters, which made two items, already ended with the Rich view showing the
      source (a parse published, no semantic document): the old "two and two" was met without a Rich view.
    - Pasted into the scene's 18,720-unit document: up to 25,000 characters the Rich view is built; from
      30,000 it shows the source with a parse; from 200,000 no parse is published, hence one item. Which
      limit refuses which was not established.
    - With its correction the suite stopped at the next test, `TestRichProjectionMaximumSourceStorageBudget`,
      with an uncaught C++ exception, in Debug and in Release. Read by the conductor in the test: its seed
      of unique lines is built from the limit (`0x1000 + line` as one UTF-16 unit), which at 131,072 lines
      wraps through the surrogates and the line feed: a seed that is no longer valid text.
  - [x] `main` corrects both tests: pull request 416 (merged on 20 December 2026, `d913ddae3`; its commits
    "Exercise a full-size paste within the rich layout budget" and "Keep large-source resource fixtures valid
    Unicode"). Its paste test now requires that the full-size paste publishes a rich document. `main` is
    merged into this branch since that day (`ca27b356b`, an ordinary merge, no conflict; the format check,
    the documentation tests, the plan anchors, the motion core scan and the changelog check pass on it).
    The question of a correction of its own for `main` is closed by this.
  - [x] The suite `Embedded` passes whole on the merged tip, in Debug and in Release (the conductor's round
    of 20 December 2026 at `e25224f22`): the first whole run since `main` broke the paste test. On the way:
    - The conductor's round before it (`a199d4e30`, Debug and Release): `Embedded` passed both paste tests and
      stopped later, at `TestTickDirtying` (see the `TextField` under `W5.4`; corrected in the test). No
      other failure was behind it.
    - Since that whole run the branch gained the video memory tests and the `Tree` row hover fade; their
      own entries name their runs.
- [x] The suite `Embedded` stopped once at its first test in Release (the conductor's round of 20 December 2026,
  `b1bfedded`, five workers building meanwhile): the sampling pass of the frame attribution, which runs a
  fixture for 0.3 s beside a sampling thread, took no sample inside a preparation or a composition ("the
  sampler takes samples inside preparation and composition"). The same round passed it in Debug, and the
  rounds before passed it in both builds. The test is part 1's (`W0.7`) and this plan does not change what it
  measures. Read as the load, not shown. Run again in the next round (`3d54cb0fe`, the same day, three workers
  building meanwhile): the test passes and `Embedded` passes whole in Release, as in Debug. If the test fails
  again, it is made to wait for a sample instead of a fixed time.
- [x] The tooling check `Tools/tests/Test-CountedCreation.ps1` failed on `main` itself (`d913ddae3`), so on this branch
  too (the conductor's run, 20 December 2026: 5 of 6 pass): three raw DirectWrite creations in
  `src/Controls/DxUi.RichPageFlow.h` (`CreateTextFormat` at line 68, `CreateTextLayout` at lines 85 and 95), where
  every counted resource is to be created through the helpers of `src/Support/CountedCreation.h`. The file came with
  the manuscript typesetting change (pull request 416) and is the same here as on `main`; this plan does not touch it.
  `Tools/tests/Invoke-ToolingTests.ps1` runs the check, so the full `validate.ps1` cannot pass on this branch until it
  is corrected. Found by a worker and confirmed by the conductor. Not corrected here: put to the developer as a task of
  its own. The conductor's run of every tooling test on `3d54cb0fe` (20 December 2026): this check and the `Expander`'s
  setter check, corrected since, are the only two that fail. On `90d1512e7`, on `d4d109dfc`, on `cc8a3d46a` and on
  `205e47584` (21 December 2026) the whole list ran to its last script and this check is the only one that fails (the
  setter check passes, 13 of 13). Corrected on this branch on 22 December 2026 with the audit corrections (`d03bedb9e`,
  "Count the paper header's DirectWrite creations"; the red-team audit remediation records it): the three creations go
  through the counted helpers, and the check passes 6 of 6 on `e801cef50` (the conductor's run). This entry stayed open
  by mistake until then. `main` itself still has the fault until this branch merges.
- [x] `TestRichTextLayoutNativeFailureTransactions` (suite `EditorControls`) failed once, in the conductor's
  round of 20 December 2026 (`a199d4e30`, Debug, four workers building and testing meanwhile): its child process
  `layout-underline-rollback`, which must end with a fatal error, had not ended after the 30 s the test waits
  ("failed underline rollback is fatal"); the child before it, `layout-effect-rollback`, ended in 1.1 s. A
  worker's run of the suite the same day, before `main` was merged, passed. This branch does not change the
  rich text layout; the merge of `main` does (`src/Controls/DxUi.RichTextLayout.cpp` and others, not read for
  this). In Release, in the same round, the suite passed and that child ended in 0.4 s; in Debug, in the next
  round (`e25224f22`), the suite passed and the child ended in 0.5 s. Seen once in three runs and not
  explained: the load, or a fault that came with `main`. Kept open: if it shows again, the suite is run on
  `main` itself.
  - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
    checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and under the
    sanitizer. The test has passed in every round since its one failure, here in the three configurations: closed as
    not seen again.
- [x] `TestFramePacingDetachFuzz` (suite `WindowHost`) ended the test program with a fast fail (`0xC0000409`, no
  assertion text) on this machine, in its random loop, since the `main` commit `76dfd0b6f` (pull request 409, 17
  December 2026), which shrinks the swap chain of a hidden window before releasing it and releases its backdrop.
  Measured on 18 December 2026 in Debug: it passes on the commit before (two runs) and fails on `main` and on this
  branch; no other change under `src` lies between.
  - [x] Cause (a worker's traces, 18 December 2026): the process ends inside the `ResizeBuffers(0, 1, 1)` call of
    that shrink when the hide is the one `DestroyWindow` sends to a shown window in `HwndSwapChain` mode; no
    exception reaches a handler. It needs no random loop and happens on WARP and on the AMD adapter alike. A plain
    hide of the same window shrinks without error, and so does the destruction of a window in composition mode. The
    messages do not tell the two hides apart (same `WINDOWPOS` flags, styles and cloaking). Not known: which
    module ends the process, and why the hosted CI passes (this machine runs Windows build 26300: a guess). An
    application that destroys a shown `HwndSwapChain` host window without detaching first would meet it; not
    tried on an application.
  - [x] Corrected on this branch (`ControlHost::DiscardSizeDependentResources`): the hide of a window that is
    being destroyed, or whose ancestor is, releases the chain without the shrink; a plain hide still shrinks. The
    host learns of the destruction from a thread `WH_CBT` hook (`HCBT_DESTROYWND`), held while a native host of
    the thread is attached. `TestFramePacingDestroyWindowReleasesWithoutShrink` shows both in both presentation
    modes and destroys a shown window for real; the worker saw it fail without the correction. Run in Debug on the
    part 2 branch: that test and the fuzz test pass (the fuzz test twice), and so do the two tests of the hidden
    release that pull request 409 added (`TestVideoMemoryUnseenTransitionsReleaseAndTrimOnce`,
    `TestNativeSurfaceBackdropReleasedWhenHidden`). Not run in Release or under the sanitizer.
  - [x] The thread hook is gone (decided by the developer on 18 December 2026: "No, shrink later"; built on 18 and
    19 December 2026). It was a mechanism every application of the library would carry on its UI thread, and
    another hook of the chain that refused the destruction would have left the window noted, its later hides then
    skipping the shrink. In its place a hide releases nothing inside its message: the host posts itself a
    registered message (`RedSalamanders.DxUi.WindowHost.HiddenRelease.v1`) and releases, shrinks and trims when it
    arrives, if it is still attached to that window and the window is still hidden. A destroyed window never
    receives it, and `WM_DESTROY` and a detach cancel it: such a window releases at its detach, without the
    shrink. A minimize still releases inside its message. The price: a hidden window's chain stays allocated until
    its thread dispatches that message. No `SetWindowsHookEx` call is left under `src` or `include`.
    - Tests: `TestFramePacingDestroyWindowReleasesWithoutShrink` (shown windows destroyed for real, in both modes)
      and the new `TestFramePacingHiddenReleaseAtNextMessage` (a hide then a destroy with no message between, a
      hide then a detach, a hide then a show, two hides in one unseen spell, a child host whose parent is
      destroyed, a hide from inside a frame), each on WARP and on the hardware adapter. Two switches give the
      paired baselines, by name: `DXUI_TEST_RELEASE_INSIDE_HIDE=1` releases inside the hide as before, and
      `DXUI_TEST_DROP_HIDDEN_RELEASE=1` removes the posted message so that a hide releases nothing.
    - The conductor's run on 19 December 2026, in Debug: `WindowHost` (the fuzz test and the video memory tests
      among them), `Rendering` and `Control` pass whole. In Release `WindowHost` does not pass on this machine: see
      the two Release failures below, both of which touch nothing of this change by what is known so far.
    - What is left, and the specification says so: the message still reaches a window being destroyed when a
      handler pumps messages (a modal dialog, a menu or drag loop) between the hide `DestroyWindow` sends and that
      window's `WM_DESTROY`; the shrink then runs on a window being destroyed, as before. Not run by the conductor
      on the branch: the sanitizer (it is part of the proof round on the merged tip).
  - [x] The fast fail hid a second failure of the suite on this machine: `TestVideoMemoryRestoreToAnotherSize`
    (`Tests/Controls/Controls.Tests.VideoMemory.cpp`, from pull request 409) required a client of 960 by 690 and
    got 639 by 458, alone too, with and without the correction. Cause, from a line the test now prints: the window
    is made off screen at 144 DPI; the restore brings it on screen at (0,0), on a monitor at 96 DPI, and the system
    scales it by the ratio of the two. A test fault, not a library fault: the chain had the client's size. Corrected
    in the test on this branch: the exact size is required where the DPI did not change; elsewhere the size must
    be another one than before the minimize; the chain must have the client's size in both cases. Run in Debug on
    the part 2 branch: the test passes alone (two runs), and the whole suite `WindowHost` passes ("All DxUi tests
    passed.", no failure line). Before the correction, the 210 tests registered after it passed when run by name.
    On a desktop of one scale the test is unchanged; not run on one.
  - [x] The correction went to `main` in a pull request of its own, ahead of the rest of part 2 (decided by the
    developer on 19 December 2026: "Yes, own PR"). Its branch, `ej/dxui-hidden-release-crash-20261219`, was cut
    from `main` and held the correction's nine commits alone; the files they touch were then identical to this
    branch's. Pushed on 19 December 2026 at `9598f7625` as pull request 415, and merged by the developer the
    same day (`c1235ddbb`). This plan's text stays on the part 2 branch: that pull request did not touch it.
    - [x] `main` (`c1235ddbb`) is merged into this branch since 19 December 2026, with an ordinary merge: 18
      commits, three pull requests on rich text beside 415. One conflict, in the rendering specification, where
      this branch had added the two paragraphs on the unseen memory next to text that pull request 415 also
      holds: both kept. The documentation tests, the plan's anchors, the motion core check and the changelog
      check pass on the merge. The conductor's build and suites on the merged tree (`c7d64279e`, the same
      day): `EditorControls`, `WindowHost`, `Rendering`, `Control`, `Foundation` and `Accessibility` pass whole
      in Debug, `EditorControls` and `Rendering` pass whole in Release, and `format.ps1 -Check` and the motion
      core check pass. Not run on the merged tree by the conductor: the sanitizer, and `WindowHost` whole in
      Release (its 25 video memory tests but the message orders one ran by name and pass).
    - The conductor's proof at `9598f7625`: `format.ps1 -Check`, the whole `validate.ps1`, the changelog check and
      the documentation tests pass; `WindowHost`, `Rendering` and `Control` pass whole in Debug; `WindowHost`
      passes whole under the sanitizer. In Release `WindowHost` stops at
      `TestVideoMemoryMessageOrdersPresentWholeFrames` (the entry below; the same test fails on `main`): the 183
      tests before it pass, the two new tests, the fuzz test and the restore test among them, and the 193 tests
      registered after it pass when run by name.
    - The comparison with `main` is in the entry below: both Release failures are on `main` on this machine, so
      the pull request brings neither.
    - `main` moved to `f5e4dca68` while the proof ran (three pull requests on rich text). The branch stays cut
      from `1bf93a1ac`; it merges with the new `main` without conflict (two files touched by both), and the merged
      result is left to the hosted checks. Not run by the conductor: any suite on that merged result.
  - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
    checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and under the
    sanitizer. `TestFramePacingDetachFuzz` passes in the three.
- [x] A motion that starts from idle repaints the whole view once on the embedded host. Found on 19 December 2026
  by the worker of the `TabControl` reorder glide; the conductor read the code. When a control asks for motion
  while the host has no request, `ControlHost::OnFrameScheduleChanged` wakes the application through
  `Invalidate()`, and an invalidation that names no control marks the whole view (`ControlHost::InvalidateFor`
  calls `PaintExtentAccess::MarkFull`). So the first frame of every motion begun from rest (a hover fade, a
  selection slide, a tab that glides) paints every control of the view, where the later frames paint the moving
  part only. The worker measured it on a `TabControl`: 48,000 pixels on that frame with the wake, 14,800 (the
  header band) without. The wake needs the application's callback and the frame epoch, not the whole region
  (`ControlHost::RequestRegionFrame` does that much). Older than part 2. Not established: the same on a window
  host (its branch of the function was not traced).
  - [x] Corrected by a worker on 19 December 2026 and on this branch: the wake of the embedded host asks for a
    frame through `ControlHost::RequestRegionFrame` and marks no region (one line of the host); the
    accessibility declaration, the timeline's new start and the published wake are as before. New test
    `TestMotionFromRestRepaintsTheMoverOnly` (embedded host, a view of 400 by 120: a `TabControl` selection
    slide, a `Button` hover fade in and out, and one tick asked of a settled control, each begun from rest):
    before, each first frame was whole (48,000 of 48,000 pixels, a far control painted); after, 23,600, 6,972
    and 6,972 pixels, and the tick that changes nothing paints 0 pixels (the worker's numbers; it saw the test
    fail with the correction taken out). A window host already repainted the mover only: the test
    `TestMotionFromRestRepaintsTheMoverOnlyOnWindowHost` (suite `Animation`) shows it for a hover fade and a tab
    slide. The worker's runs: 19 suites whole in Debug (`WindowHost` and `Rendering` among them), the new tests
    in Release and with the sanitizer; no existing test changed. The conductor's runs on the merged commit
    (`1484dffec`): the suites `Embedded`, `Control`, `Accessibility` and `WindowHost` whole in Debug,
    `Embedded` and `Animation` whole in Release; the embedded test prints the same numbers in both (23,600,
    6,972 and 6,972 of 48,000 pixels, 0 for the tick), and the window-host test passes in Release. In Debug the
    window-host test did not run in the conductor's round (the suite `Animation` stopped before it on a slow
    test's time limit, see "The window-host motion catalog" below); the worker ran it in Debug.
  - Moved to the plan of older faults (`F10`) on 23 December 2026, by the developer's decision on older faults. Seen by
    the same worker, not corrected: a focus change repaints the whole view by itself (`ControlHost::SetFocusControl`
    ends with an invalidation that names no control), on a window host too, with or without a focus ring fade. Every
    Tab key press or click that moves the focus is a whole frame. Seen on a window host: 1 present, none partial, a far
    control painted. Both new tests leave the focus fade out for that reason. Older than part 2. A correction has to
    find first what else draws from the focus (a selection shown as inactive, a default button, a container that shows
    the focus inside it).
  - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
    checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and under the
    sanitizer. The whole repaint at a focus change stays `F10` of the plan of older faults.
- [x] Two failures of the suite `WindowHost` in Release on this machine (AMD Radeon as the tests' hardware adapter),
  found by the conductor's run of 19 December 2026; the suite passes whole in Debug. A worker diagnosed both the
  same day; the second is a fault of its test and is corrected, the first waits for a decision.
  - [x] A minimized or hidden window on a composition swap chain appears to keep 10 MiB of video memory in Release.
    `TestVideoMemoryHiddenWindowReturnsItsSurfaceOnHardware`, run alone: it fails 1 time of 5 on the branch and 3
    of 5 on the commit before the hidden release moved to the next message, so the failure is older than that
    move. Every one of the ten runs prints `shown 19652608 B, hidden 19652608 B` for the composition chain; the
    test passes when its baseline (the same window closed) keeps 19,652,608 B too, and fails when the baseline
    falls to 9,166,848 B. In Debug the hidden window falls to 10,215,424 B. The report-only steps of
    `TestVideoMemoryReleaseStepsOnHardware` say the same of a minimize: in Release the library's release leaves
    19,652,608 B, still there 30 compositor frames later, where a flush made by hand 5 compositor frames after the
    release returns 10,485,760 B. The `HwndSwapChain`, the default mode, returns its memory in both
    configurations. Pull request 409 added the shrink of a hidden chain for this very case and measured, on another
    Radeon (860M), a hidden composition window falling to its closed reference in Release; on this machine it does
    not, whether the shrink runs inside the hide or one message later. Measured by a worker the same day in
    Release, the test alone, each run a process of its own: at `main` (`1bf93a1ac`) the hidden composition window
    kept its 19,652,608 B in 8 runs of 8 and the test failed 4 times of 8; on this branch (`d71583027`) it kept
    them in 8 of 8 and the test failed 3 times of 8. The conductor read three of the `main` runs in their logs. So
    `main` shows it on this machine: the fault is older than part 2, and the correction of the destroyed window
    neither brings it nor removes it.
    - Cause, from the worker's experiments (Release, this adapter; temporary code, not kept): the compositor still
      holds the swap chain when the library releases it. The chain has 2 references before the release and still 2
      after `SetContent(nullptr)` and `Commit`; the release, a flush, the trim, 30 compositor frames and a second
      flush then return nothing. So the conductor's first reading (a flush made too early) was wrong. With
      `IDCompositionDevice2::WaitForCommitCompletion` called after the commit and before the release, the UI thread
      blocked 46.6 ms and the flush returned the 10,485,760 B (the conductor read both logs). Tried without a wait,
      and returning nothing: no `SetContent(nullptr)`; the visual dropped and a second commit; a commit and a wait
      made after the release. The memory comes back at the window's next show; while every window of the thread
      stays unseen, nothing returns it.
    - Not explained: why Debug returns it at once (2 references after the commit there too; the D3D debug layer
      forced on in Release changes nothing; the commit and the release are 0.23 ms apart in Release and 0.84 ms in
      Debug), and why the Radeon of pull request 409 returned it. Not tried on another adapter.
    - What a user of the library loses: in the composition swap chain mode (not the default), about 10 MiB for
      each minimized or hidden 1080p window, until its next show; seen on this adapter, in Release. An
      `HwndSwapChain` window is not affected. WARP reports no video memory and cannot be judged.
    - [x] Decided by the developer on 19 December 2026: "Accept and document". The three ways put to the
      developer, since each correction waits or wakes while the window is unseen and nothing was built: (a) wait
      for the commit inside the release: the memory returns at once, and the UI thread is blocked about 47 ms at
      each minimize or hide of such a window; (b) clear the content at once and release the chain later, from one
      posted message or one timer after the commit has completed: nothing blocks, one wake while unseen, and not
      proven to return the memory (only a wait made before the release did); (c) accept it, name the exception
      in the specification and make the tests say so. The developer chose (c). Way (b) stays a possible later
      item, not planned.
    - [x] The exception named in the specification and in the hosting guide, and the two tests made to say what
      is true for each swap chain mode. On this branch since 19 December 2026 (a second worker finished the first
      one's draft once the growth of the next point was measured). The composition case of each test runs four
      unseen spells and requires, for each: the release made (counted), no chain held while unseen, the memory
      while unseen not above that spell's shown level, and after the show that level plus what the trim leaves
      (bounded at 3 MiB a spell, the next point); it reports whether the chain's memory came back while unseen
      (it did in every run of that day, in Release too: the case this entry was opened for did not show) and the
      growth over the spells. The `HwndSwapChain` case is as before: one spell, no more than the closed window
      leaves. The worker's runs: each test alone 8 times in Release (16 of 16 pass), 3 times in Debug, once with
      the sanitizer; both fail in both modes with the library's release turned off; the suites `WindowHost` and
      `Rendering` whole in Debug; the 25 video memory tests but the message orders one in Release. The
      conductor's runs at `c7d64279e` the same day: `WindowHost` and `Rendering` whole in Debug, and in Release
      those 25 tests by name: all pass. In both, the composition case gave back its chain's memory in each of
      the four spells (10,485,760 B) and the shown level grew by 2,600,960 B then 2,097,152 B a spell (from
      20,701,184 B in Debug and 19,652,608 B in Release), the growth of the next point.
    - [x] Each unseen spell leaves about 2 MiB of video memory behind, in both swap chain modes, in Release and in
      Debug (the same worker, 19 December 2026; the conductor read one log). A hidden composition window shown
      again, four times in a row: 19,652,608 B at first, then 22,253,568, 24,350,720, 26,447,872 and 28,545,024
      B (2,600,960 B the first time, then 2,097,152 B each); its level while hidden rises the same way
      (9,166,848, then 11,767,808, 13,864,960 and 15,962,112 B). Minimize and restore give the same numbers;
      an `HwndSwapChain` window grows the same way (32,907,264 to 39,198,720 B over four spells). With the
      release turned off there is no growth on a hide and 503,808 B once on a minimize. The four spells take
      under two seconds.
      - Measured by a second worker the same day (the conductor read its logs of the 40 spells and of every
        variant). It goes on, linearly: 40 spells leave 84,389,888 B in each of the four cases (composition or
        `HwndSwapChain`, hide or minimize), in Release and in Debug, and private bytes grow about as much. It
        does not come back: not after 120 compositor frames, a further hide, the window's close, nor a trim;
        only when the thread's device is released. `main` has the same release path.
      - What makes it: the `ID2D1Device::ClearResources(0)` of the trim that runs when no window of the thread
        holds a chain, followed by the next frame. Ten spells each: with the release as it is, 2,097,152 B a
        spell; with the trim made without that call, 503,808 B once and then nothing (over 40 spells too); with
        that call kept and `IDXGIDevice3::Trim`, the flush, the shrink or the content clear left out,
        2,097,152 B a spell; and the same call on a shown window, with no spell at all, leaves 2,097,152 B at
        each call. Without the call the level while unseen is the same at the first spell (9,166,848 B), so on
        this scene the call returns nothing that can be measured.
      - Who holds it: no object the library or Direct2D references. The Direct3D 11 debug layer's live objects
        (internal ones included) and DXGI's keep the same count by type from the first spell to the fortieth.
        It is held below the Direct3D 11 runtime, by the driver or the system, on this AMD Radeon. Not run on
        another adapter (the window host has no way to choose one); WARP's private bytes show no trend.
      - What a user of the library loses today, on such hardware: 2 MiB of video memory and about as much of
        the process's own memory at every hide or minimize of the last shown window, never returned while the
        application runs. Forty of them cost 84 MiB.
      - [x] Looked for by a third worker on 19 December 2026 (its report; the conductor read its commit, not
        its logs): whether another adapter does the same, what the call returns on a scene rich in text and
        effects, and whether a call that spares what was used lately returns the rest without the growth.
        - Other adapters, through an embedded host on a device of each (20 calls of clear, flush, trim and
          frame): the AMD Radeon leaves 241,664 B once on the `FX13` scene and nothing on a rich scene; the
          NVIDIA RTX 5080 and WARP show no trend. So the growth needs the window host's path (swap chain and
          present).
        - It needs content too. Of scenes of one control each, only a `Checkbox` or a `Toggle` with its text
          grew (2,097,152 B a spell); an empty scene, `Label`, `TextField`, `Button`, `Slider`, `ProgressBar`
          and a `Checkbox` without text did not. The Direct2D resource was not named.
        - What the call returns while the window is hidden: 2,621,440 to 2,883,584 B on a 1080p scene made to
          fill Direct2D's caches (text in 8 families and 16 sizes, 40 gradients, a blur, a shadow, transient
          surfaces): 15,962,112 B with the call, 18,845,696 B without. On `FX13`, nothing measurable.
        - A call that spares what was used in the last 1, 5 or 30 s does not remove the growth: a window left
          idle longer than that before its hide grows as today.
      - [x] Decided by the developer on 20 December 2026: "Drop the clear". The unseen trim without the
        Direct2D clear, built by that worker (`2018693de`), is on this branch since that day (`f3f6091a6`).
        The six spells of each test then leave 503,808 B once and nothing after; the tests require every
        show within 1 MiB of the level before the first spell and count no clear. It loses what the clear
        returned while unseen, the 2,883,584 B above on a rich scene (bounded in principle by the 32 MiB
        texture cap): the two numbers the developer was given. The specification, the hosting guide and the
        fragment say so.
        - [x] The conductor's runs on this branch (`9df66893f`, 20 December 2026) FAIL in one test, and for a reason
          that is not the branch's code: since the reboot of that day the tests' default hardware adapter is the NVIDIA
          RTX 5080 (the AMD Radeon until 19 December; nothing in the repository chose it).
          `TestVideoMemoryMinimizedWindowWithinBudgetOnHardware` fails there in Debug (suite `WindowHost`) and in
          Release (by name) with the same figures: a minimized `HwndSwapChain` window at 1920x1080 holds 9,478,144 B
          where its closed window leaves 9,216,000 B, 262,144 B more than the test allows (64 KiB). On the AMD Radeon
          the two were equal (9,428,992 B, 19 December). The test's reference is trimmed WITH the Direct2D clear and
          the minimized window without it, so the conductor reads the 262,144 B as Direct2D's cache, which the decision
          keeps: not verified. One run supports it: a worker's `WindowHost` run in Debug on the RTX 5080 that day, on a
          base that still made the clear (`c120b0d2f`), prints 9,216,000 B for the minimized and for the hidden window.
          The test program stops at its first failure: the video memory tests registered after this one have never run
          on the RTX 5080. Reconciled on 23 December 2026: corrected in the tests (`c0955c82e`); the conductor's runs
          pass since.
        - [x] Measured and corrected in the tests by a worker, on this branch since 20 December 2026
          (`c0955c82e`; tests and texts only, the library is not changed). All on the NVIDIA GeForce RTX
          5080, the FX13 window at 1920x1080:
          - Each of the 26 video memory tests alone, in Release: three failed before, all for the same
            262,144 B (the minimized window, the hidden window, the minimized window beside an
            `EmbeddedHost`); the other 23 passed, the message orders test among them (3 runs of 3).
          - The 262,144 B are Direct2D's cache: a clear made by the test after the library's trim brings
            the minimized and the hidden window from 9,478,144 B to 9,216,000 B, exactly what the closed
            window leaves (18,386,944 to 18,124,800 B beside the 8,908,800 B of an application device).
            The swap chain and everything else are returned by the library.
          - A trim WITH the clear leaves nothing behind at each spell on this adapter: over 6 and over 20
            minimizes or hides, in both modes, with the clear and without it, the first show ends
            49,152 B below the level before and every later spell leaves 0 B. On the AMD Radeon the
            clear left 2,097,152 B at every spell, the reason for the decision. So on this adapter the
            decision costs 262,144 B held while the window is unseen and buys nothing; on the Radeon it
            stopped the growth and cost nothing measurable for FX13. One run of each count.
          - The three tests now ask two things: once the test has cleared Direct2D's cache, the unseen
            window holds no more than its closed window leaves (within 64 KiB, as before); before that
            clear, at most 1 MiB more (four times what was measured; a kept swap chain, about 16 MiB,
            still fails). With the bound set to 0 the three tests were seen failing by 262,144 B.
          - The specifications, the hosting guide and a changelog fragment give the figures of each
            adapter by its name.
          - The worker's runs after the change: the 26 tests alone in Release; the three corrected tests
            in Debug and with the sanitizer; the suite `WindowHost` whole in Debug (it passes again).
            The conductor read the change and compared the report with the logs (the 26 results, the
            printed figures, the 20-spell series, the failures with the bound at 0).
        - [x] The conductor's run in Debug on this branch (`9dec43e5a`, 20 December 2026): the suite
          `WindowHost` passes whole, the video memory tests included.
        - [x] The conductor's second run in Release (`b1bfedded`, 20 December 2026): the 25 tests by name
          all pass, the shown window rendering 38 times in 300 ms in each of the six cases, and the suite
          `WindowHost` passes whole in Release. The failure of the first run, kept below, is read as the
          load.
        - The conductor's first run in Release, the 25 tests by name, the round before: 20 pass, with the figures
          of the worker (9,478,144 B held, 9,216,000 B after the clear, 262,144 B of cache), then
          `TestVideoMemoryIdleWhileUnseen` FAILS a condition it sets before it measures: a shown, animating
          window must render 3 times in 300 ms, and it rendered 38, then 5, then 2 times in three cases of
          the same run, while five workers were building (14 to 32 in the Debug run). The 4 tests after it
          did not run.
        - Not measured again: the AMD Radeon (the tests cannot choose their adapter), so the Radeon
          figures in the texts are those of 19 December 2026.
        - The worker's runs: the two tests and the transitions test 8 times each in Release and 3 in Debug;
          the suites `WindowHost` and `Rendering` whole in Debug; the 25 video memory tests but the message
          orders one in Release; both tests seen failing on the unchanged library with the new bound.
        - The conductor's runs of that commit (20 December 2026): the suite `WindowHost` whole with the
          sanitizer and, in Release, the 25 video memory tests but the message orders one, by name: all pass.
          In both, each of the two composition cases (hide, minimize) leaves 503,808 B at the first of its six
          spells and 0 B at each later one (20,701,184 to 21,204,992 B with the sanitizer, 19,652,608 to
          20,156,416 B in Release). The format check and the motion core check pass on it.
        - Not run by anyone: the change selection check, the compiler-free validation, the 40 spells after
          the change.
        - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
          the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
          under the sanitizer. The compiler-free validation passes on `a0ef04820`. The 40 unseen spells were not run
          again: the video memory tests of `WindowHost` pass in the three configurations.
    - [x] The tests were not honest: the hidden test and `TestVideoMemoryMinimizedWindowWithinBudgetOnHardware`
      depended on their baseline (the window closed), which falls or not from run to run. A baseline settled by a
      commit and a wait after the close did not fall either (tried by the worker, taken out again). The worker
      added one report-only row to `TestVideoMemoryReleaseStepsOnHardware` (the second flush, after the frames).
      The conductor's whole Release run of the suite on this branch (`75c42a498`, 19 December 2026) stopped on
      the second of them: "a minimized window holds no more video memory than its closed window leaves". The
      tests of the point above no longer judge the composition case against that baseline. The conductor's
      Release run at `c7d64279e` (19 December 2026) of the 25 video memory tests but the message orders one,
      by name: all pass.
  - [x] `TestVideoMemoryMessageOrdersPresentWholeFrames` failed once, on one order of 68: on the hardware adapter
    in `HwndSwapChain` mode, "deferred damage, redraw suppression, targeted invalidation" showed its frame at the
    second read of the window and not at the first (2,349 pixels differed at the first), where the test asks an
    `HwndSwapChain` for the first. That order releases nothing. Two other builds were running. A worker had seen
    the same test fail once in Release the day before. Measured by a worker on 19 December 2026 in Release, the
    test alone, each run a process of its own, other builds running: it failed 7 times of 12 at `main`
    (`1bf93a1ac`) and 5 of 12 on this branch (`d71583027`), every time on this one order and with the same numbers
    (the conductor read one `main` run in its log). So `main` shows it on this machine and it is older than part
    2. On the crash correction's own branch (`9598f7625`), the conductor's eight runs: 4 failed, the same way.
    - Cause (the worker, 19 December 2026): the test reads too early; the library is not at fault. The order
      removes the frame-latency object (`DebugSetFramePacerWaitableForTest(nullptr)` does not give the chain's own
      object back), so its frame is presented unpaced. The specification says of such a present that it "does not
      block under latency 1 but queues" ("Frame pacing"): it queues behind the scene's first frame when the
      compositor has not taken that frame yet, and the window then shows the older frame for one more compositor
      frame. The library promises the whole frame at the first read for paced frames, and the host never
      presents without a unit outside this seam.
    - Corrected in the test: the order first awaits a frame credit, which retires the scene's first frame. What
      it requires is unchanged (the whole frame at the first read, for every order). The worker's loop of that
      order with the correction: 0 of 200 first reads differ (the conductor read the line). Its loop without the
      correction did not run (a fault of its script), so the rates above are the evidence for "without".
    - The conductor's 12 Release runs with the correction, the test alone, on this branch (`75c42a498`), two
      workers building and testing meanwhile: the corrected order passed 12 times of 12, and 4 runs failed, each
      on one other `HwndSwapChain` order (three on the hardware adapter, one on WARP): "hide,
      RenderInitialFrameForShow while hidden, show"; "hide, change content, show"; "region frame painted,
      minimize before its present is read, restore"; "minimize, restore, then a region frame". The sign is the
      same: the first read differs (1,597 to 1,934 pixels), the second equals. None of these orders had failed in
      the 32 runs made before the correction, and the correction touches one order only (each order has a window
      and a thread of its own).
    - [x] Not explained: why these orders fail now. The read waits one compositor frame (`DwmFlush`) and then
      asks the first read to be the whole frame; a present that reaches the compositor a frame later is read
      stale. Whether the machine's load during the runs did it, or the rule is too tight on this machine (two
      adapters, two refresh rates), is not established. Owed: the same 12 runs with nothing else running.
      - [x] Taken on 24 December 2026 at 05:40 with no build, no test and no worker running: twelve Release runs, the
        test alone in a process of its own, of the program built from `d6a03871d` in the verification folder. 12 of 12
        pass. Each run plays 68 orders, 34 on WARP and 34 on the hardware adapter (here the NVIDIA GeForce RTX 5080),
        and every order of every run is "ok": 816 of 816. The four `HwndSwapChain` orders that failed while two workers
        were building pass each time. That points to the load of the machine during the earlier runs and does not prove
        it; the rule the test states is unchanged.
- [x] The `Grid` header's bottom line showed only beyond the last column: `Grid::Paint` draws the line over the
  whole header and then each column header's fill over it. Seen in the placeholder tiles of W10.3 (light, at 200%:
  the line `BDBDBD` begins at x 564, the end of the last column; the header's fill runs the whole width). The same
  order of painting was there before part 1 (read at the parent of its merge). The design system preview draws a
  line under every column header. A correction changes the picture of every `Grid`. Decided by the developer on
  18 December 2026 ("Yes, draw the line"): the line is drawn under every column header. Built on 19 December 2026:
  the line is drawn after the column headers, with the colour, the place and the thickness it had (1, 1, 2 and 2
  device pixels at 100, 125, 150 and 175%, now the same under a column header as beyond the last column); the
  vertical separators between column headers end at it. The header's height, the first row's top, the hit areas
  and the UI Automation rectangles do not change. The specification and a changelog fragment say so.
  - Tests (suite `Grid`), run by their author in Debug, in Release and under the sanitizer:
    `TestGridHeaderLineShowsUnderEveryColumnHeader`, from pixels, in the light, dark and high-contrast themes at
    96, 120, 144 and 168 DPI, and right to left in the light theme, each with a plain, a hovered, a pressed, a
    resized and a dragged column header (seen failing before the change: no line under the first column header,
    1 pixel beyond the columns); `TestGridHeaderHoverRegionFrameEqualsWholeFrame`, a guard only (it passed before
    the change too: a header hover repaints the whole `Grid`).
  - Pictures: of the gallery's 282 tiles at 100% in the light, dark and high-contrast themes, 6 differ (`Grid /
    Cell variants` and `Grid / Rows still loading`, in the three themes), each on that one pixel row. The nine
    `Grid` pictures of the W10.3 receipt are captured again; the W5.13 sheet is not (a dated note there names the
    two tiles), and the sheet under `docs` is not republished. The conductor read the change and its tests and
    opened the tile at 200% in light and dark: the line runs under both column headers and on to the right edge.
  - The conductor's run on this branch the same day, in Debug: the suites `Grid`, `Theme` and `Accessibility` pass
    whole.
- [x] The gallery capture was not the same at every run for one tile: of two complete captures of 1,116 tiles (18
  December 2026, Release, WARP, two other builds running), `150/light/richtexteditor-native-c-colored-mathematics`
  differed in the first (20 pixels in a box of 15 by 71, at most 11 levels, at the start of the three source lines
  of the display formula); a third capture of that tile equals the second. Looked for the same day and not
  reproduced: 8 captures of the whole sheet at 150% light, 20 of the tile alone and 8 more under load all give the
  second run's picture, and no other tile differs; a further whole capture on the part 2 branch differs from the
  first run in that tile alone at 100, 125 and 150%. So the first run is the odd one; no cause is established
  (a guess, not measured: a glyph rasterisation that depends on load). Nothing was changed.
  - [x] Explained since 23 December 2026, by the conductor's reading of the two records: the same tile and the same 20
    pixels as the font first used that failed `TestGalleryTileCaptureAtOneHundredPercentMatchesTheSheet` (below, with
    that test): Windows draws some glyphs of a face a little differently just after the machine first uses it. Not a
    fault of the library; the gallery now paints a sheet until two paints are equal before it captures. At the
    republish of 24 December 2026 two captures of the six published pictures are equal byte for byte.
- [x] At 175% the gallery cut 31 of its 93 tiles one pixel off: the tile's frame was 1 pixel wide on the right
  where 2 are drawn, and 11 of those pictures began one column before the frame; the same in the three themes
  captured, none at 100, 125 or 150%, the controls inside not affected. The fault was the capture's: it rounded
  each tile edge in double precision, where the library snaps the card's frame in float, and at 175% some edges
  land on an exact half (432.5 in float, 432.49999 in double). Corrected on 18 December 2026: the cut rounds as
  the library does (`GalleryTileRectPx`), and the tooling gained a measure of a picture's four frame edges
  (`Measure-GalleryTileFrame`, two cases). The author's captures before and after (1,395 pictures each, five
  scales, three themes): 93 pictures change at 175%, each by the cut alone with no other pixel differing, none at
  the other scales. Captured again on the part 2 branch and measured by the conductor's own script: at 175% all
  93 tiles have a whole frame in each of the three themes, the pictures that differ from the first capture are
  exactly those 93, and the placeholder receipt of `W10.3` is still identical at 100, 150 and 200%. The pictures
  and hashes of the `W5.13` receipt are the first capture's: at 175% they show the cut for those tiles.
- [x] In `FX9` on the embedded host every frame of the `Grid`'s scroll paints the whole view (1,280 by 720;
  `frame.paintRegionFull` in 1,200 of 1,200 steps, in part 1's receipt of 2 December 2026 as in the `async` one), so
  the `Tree` beside it, which does not change, is painted and its 26 rows read at every frame (31,200 content
  reads). Read in the receipts.
  - Explained on 19 December 2026, from the code and the scene, not by a run: it is the rule that a paint region
    above half the view becomes the whole view (`PaintExtentAccess`, `src/Controls/DxUi.cpp`: "a full repaint
    costs about as much and needs no clip per rectangle"). The scene gives the `Grid` 66% of the width: 832 by
    704 of 1,280 by 720, 63.6% of the view, and a scroll repaints the `Grid`. Not a fault of the `Grid` nor of
    the host.
  - Closed as a stated limit on 23 December 2026, with `W0.10` (`D8` of `MotionTestGapsFollowUp_2026-12-23.md`): no
    scroll-specific work is built. the rule counts area, not what the rest costs. Here the rest is a `Tree` of 26 rows,
    painted at every scroll frame of its neighbour. A scroll that moves pixels instead of repainting them is `W0.10`'s
    subject and would change this first.
    The developer decided on 24 December 2026 that it is built after the merge
    ([ScrollRectangle_2026-12-24.md](../WIP/ScrollRectangle_2026-12-24.md)).
- [x] `Specs/Core/Core_PerformanceAndResources.md` quotes 575 B per visible `Grid` cell where receipts give about 592
  to 596 B.
  - Where the two figures come from (read on 19 December 2026): the figure is the retained bytes of the `Grid`'s
    cell row divided by the visible cells (120 on `FX9` at 1,280 by 720). The `W9.4` receipts give 69,024 B, so
    575 B; the `W10.1` receipts of 11 December give 71,072 B, so 592 B (and 71,488 B, 596 B, with one million
    rows): 2,048 B more for the row since `W9.4`. The specification's 471 B at 1080p and 4K (87,296 B there)
    has no later receipt in the repository.
  - [x] Measured again by the conductor on this branch (`8d52a292d`, 19 December 2026; Release, embedded host,
    WARP, no window; receipts not kept in the repository): 71,072 B and 592 B at 1,280 by 720; 71,488 B and
    596 B with one million rows; 89,344 B over 185 cells, so 483 B, at 1080p and at 4K; 57,024 B and 475 B on
    the asynchronous variant. No cell keeps a layout in any of them. So every variant holds 2,048 B more than
    in the `W9.4` receipts, whatever its number of cells.
  - What the 2,048 B are (read in the code): the entry of the cell table gained one field after `W9.4`, the
    count of the units it shaped (`shapedUnits`, in the review corrections of 3 December), and with its
    alignment that is 8 B per entry. 2,048 B is then the room of 256 entries, which fits a table that starts
    at 32 entries and doubles; that last step is the conductor's arithmetic, not a measured capacity.
  - [x] The specification's sentence and the one in `docs/performance.md` now give both figures: 575 B and
    471 B in the item's own receipts, and 592 B at 1,280 by 720 in those of `W10.1`, with the reason. The
    483 B at 1080p and 4K is in this entry only, since no receipt in the repository carries it. The budget
    (1 KB per visible single-line cell) is unchanged and kept.
- [x] The embedded host delivers a pointer move twice.
  - Read in the code on 19 December 2026: for a move with nothing captured, `EmbeddedHost::DispatchPointer`
    (`src/Rendering/Embedded.cpp`) calls `ControlHost::UpdateHover`, which itself hands the move to the hovered
    control, and then hands it to the control under the pointer again in its own dispatch. A window host hands
    it once (through `UpdateHover` alone). Seen in part 1's `FX9` receipt: a `Grid` hover step asks its model
    two hover queries on the embedded host.
  - [x] Corrected by a worker and on this branch since 20 December 2026 (`88885d8e3`): `ControlHost::UpdateHover`
    returns whether the hovered control handled the move, and `DispatchPointer` reports that result for a move
    with nothing captured instead of handing the move over again. Its return value keeps its meaning (a control
    handled the move). A captured control, and a control another contact holds (the move is consumed and returns
    true), are unchanged.
    - The counts, by one scenario both hosts run (a control that handles its moves, one that declines them, a
      disabled one): entering, over and leaving a control, 2 moves heard on the embedded host before and 1
      after, 1 on a window host; over nothing or over a disabled control, 0 on both; captured, 1 on both.
    - One case changed beside the count: when a hover callback changes the tree, the embedded host handed the
      move to the control then under the pointer; it now hands none, as a window host does, and the next move
      reaches that control.
    - The `FX9` hover gate (`TestFx9GridHoverRepaintsOnlyItsRows`) now allows one hovered-cell query per move
      where it allowed two: a hover step asks its model for 11 cells, 12 before. The `FX9` receipts in the
      repository still hold the older figure; not recorded again.
    - Not changed and not tested: during the hover's delivery the embedded host has not yet marked its contact
      as dispatched, which a window host does for its whole message (it matters for press ownership, a menu
      loop started from a move handler and contact moves). A move on a control another contact holds was read
      in the code; no test covers it.
    - The worker's runs: its two tests (`TestPointerHitEmbeddedMoveReachesItsControlOnce`, seen failing on the
      library before the change; `TestPointerHitWindowMoveReachesItsControlOnce`, the reference) and the hover
      gate in Debug, in Release and with the sanitizer; `Embedded`, `Control`, `Grid`, `Tree`, `Animation`,
      `Accessibility`, `WindowHost` and `Rendering` whole in Debug; 19 suites whole in Debug after its
      formatting.
    - [x] The conductor's runs (`9df66893f`, 20 December 2026): the suites `Rendering` and `Grid` whole in
      Debug and in Release and `Control` whole in Debug passed (the window host's test of the single delivery
      among them); the hover gate asks 11 cells at each of its 14 steps in both builds. The embedded host's
      tests of the delivery come after the paste test at which the suite `Embedded` stops, so the conductor
      ran their group alone (`--test-pointer-hit`) in Debug and in Release: exit 0, "embedded pointer move
      reaches its control once" passed. Not run by the conductor: the sanitizer.
    - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
      checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and under the
      sanitizer.
- Moved to the plan of older faults (`F14`) on 23 December 2026, by the developer's decision on older faults. UI
  Automation raises no bounds-changed event for rich elements: a move of a `RichTextEditor` by a transform or a scroll
  raises the event for the control's own fragment and the password reveal button only, not for its semantic and
  annotation elements, so a client that keeps their rectangles is not told (they are right when asked). Older than this
  work. Not assigned.
- [x] Thumb sizes at 150 and 175%.
  - [x] Looked at and measured by the conductor on 24 December 2026, in the review tiles the republish captured at 150
    and 175% in the light theme. The thumb of `ScrollPanel / Internal scrollbar` is 11 by 61 device pixels at 150% and
    13 by 71 at 175% (7.3 by 40.7 and 7.4 by 40.6 DIP); the `Grid`'s, in `Grid / Edge fades`, 10 by 43 and 11 by 50
    (6.7 by 28.7 and 6.3 by 28.6 DIP); the `Tree`'s, in `Tree / Edge fades`, 12 by 53 and 14 by 62 (8.0 by 35.3 and 8.0
    by 35.4 DIP). Each keeps its size in DIPs at both scales within one device pixel, and its edges are whole. The
    measure counts the thumb's own grey and leaves out its antialiased rim. Where this row came from is not traceable
    (part 1 handed it over as these five words): it is closed on this look.
- [x] Found while proving part 1 with the sanitizer (13 December 2026):
  - [x] The `Grid` asked its model from its pointer leave (`Grid::OnMouseLeave` (`src/Controls/DxUi.Grid.cpp:6948`))
    while the host reset its interaction state (detach, root replacement, `ResetInteractionState`), which `main` did
    not. A caller whose model dies before its host breaks the contract of `SetModel`, but it was harmless before: a
    window that closed with the pointer over a row read a destroyed model. Corrected in part 1: during the reset the
    leave invalidates the whole `Grid` as on `main` and asks the model nothing (5 calls before, 0 after, for a hovered,
    a focused and a captured `Grid`, at a detach, a root replacement and `ResetInteractionState`). The `Tree` asked
    nothing and is unchanged.
  - [x] `Grid::SetModel` (`src/Controls/DxUi.Grid.cpp:1691`) forgot the row availability when an availability model was
    assigned while the asynchronous-row state existed (the second assignment, even of the same model): pending rows
    were then read as ready, without a placeholder and without a want. Corrected in part 1: an availability keeps or
    creates the state; only a model that is not one frees it.
  - [x] Nine tests declared their model after their host, so the model died
    first (`Controls.Tests.RetainedTextLayouts`, `Embedded.Tests.EmbeddedAccessibility`,
    `Embedded.Tests.GridGlyphRuns`, `Embedded.Tests.LocalizedLayout`): reordered on 13 December 2026, with one more in
    `Embedded.Tests.EmbeddedTextInput` and the two the sanitizer met (`Embedded.Tests.PaintRegions`).
  - Deferred to the plan of deferred tests (`T32` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026, by
    the developer's decision ("user visible only"). The runs it names belong to this branch's final proof round. The
    same order remains in about 290 places under `Tests/Controls` (a local model declared after its `WindowHost` or
    attached window, mostly in the `Grid`, `Tree`, accessibility, rendering and animation tests), and for one tree
    delegate in `Embedded.Tests.EmbeddedAccessibility`. Not reordered: a pass of its own, by script. The sanitizer runs
    of those suites pass, and the product correction above is what protects an application.
  - [x] The sanitizer run of `Embedded` stops at its first report: the tests behind it count as proven only once the
    suite passes whole. It passed whole on 13 December 2026, with the two tests corrected.
  - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
    checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and under the
    sanitizer.
- [x] Three tests of the tooling list failed on the branch and were corrected in part 1 (13 December 2026): the
  motion core allow list (the layout glide flags, the `Tree` glide state and the shared element colours added with
  true reasons, four stale entries removed), the one way to assign a property (the three panel glide setters now
  assign through it; `PageIndicator` checks that it still lives after a call that can run application code; the two
  `Grid` state texts and the no-op `ThroughputGraph` duration are allowed with their reasons), and the plan
  anchors (this plan now anchors 16 open points to code). The reduced validation run before a push does not
  include these tests, and the workers skip the tooling tests: the WHOLE tooling list runs before a pull request is
  called ready.
- Moved to the plan of older faults (`F15`) on 23 December 2026, by the developer's decision on older faults.
  `Grid::SetPendingStateText` and `SetFailedStateText` store their text and publish nothing: a text changed while
  pending or failed rows are shown keeps the old accessible name until something else publishes (read in the code, not
  tested). Set the texts before rows are shown; to correct or to state as the contract.
- [x] A fault older than this plan, seen in the regenerated gallery and corrected in part 1 (14 December 2026): in a
  high-contrast theme, marks were drawn straight on the window in the selection fill or in a colour derived from it,
  which only promises that the selection text reads on it. With a dark selection colour on a black window they stood
  between 1.94 and 3.9 to 1: the Hyperlink `Button` text, the `ProgressBar` fill, the `Slider` touch halo, the busy
  glyph of a `Grid` row and header with the progress fill of a `Grid` cell, the icon of an unselected `List` or
  `Tree` row, and the focus stroke of a palette made by `MakeThemePalette` (the border of a focused field, the caret,
  the rectangle of the current row; the two-ring keyboard focus ring already used the text colour). One internal
  rule serves them all (`ResolveHighContrastMark`): the colour is kept when it reaches 4.5 to 1 against the window
  background; otherwise the mark takes the accent when that does, the text colour when it does not. A theme outside
  high contrast, and a high-contrast theme whose selection colour reads, do not change. The tests were seen failing
  first and the high-contrast gallery sheet was republished.
- [x] A fault of `W5.12`, found by the first run of the `Menu` suite on a desktop and corrected in part 1 (14
  December 2026): every menu popup window was one pixel larger than its surface on each side. `W5.12` made the
  margins around the surface zero, but the helper that turned them into pixels keeps one pixel of any extent. The
  menu sat one pixel up and left of its computed place, and a strip two pixels wide at its right and bottom edges
  showed DWM's backdrop without the menu's fill. A zero margin now stays zero pixels (`DipMarginToPixels` in
  `DxUi.Menu.cpp`). `TestMenuPopupCompositionHostWindowIsTheTightSurfaceBounds` (suite `Menu`, focus-taking)
  measured a window of 130 by 100 pixels around a surface of 128 by 98, and now prints what it measures. The same
  bound is checked without the focus in `TestPartialPresentMenuPopupRowHighlightReachesThePresentedImage` (suite
  `WindowHost`), seen failing without the correction (one pixel on each side at 144 dpi) and passing with it. The
  gallery's theme sheets were regenerated: their menu pictures no longer carry the two extra pixels. With the
  correction the `Menu` suite passes whole on a desktop: see the focus-taking suites above.
- Moved to the plan of older faults (`F7`) on 23 December 2026, by the developer's decision on older faults. Left as
  they are in a high-contrast theme, to decide (14 December 2026):
  - the border colours of a palette made by `MakeThemePalette` are about a fifth of the text colour (1.8 to 1 with
    the gallery's colours, computed), so the outline of an unchecked `Toggle`, `Checkbox` or `Radio` is weaker than
    the checked one, which is a selection fill under the selection text;
  - the `ProgressBar` track stays close to the window colour, as in the built-in light theme: a visible track needs
    a colour that reads on the window and differs from the fill, and the palette has no such role;
  - the `Slider` touch halo has no test from pixels: the rule is tested where the colour is resolved;
  - in the gallery the rich text view's focus rectangle, quote bar, image outline and table rules follow the
    correction through the focus stroke; its search highlight outline stays in the selection fill.
- [x] FAULT older than this plan (`main` has the same line), found on 21 December 2026 behind a failing test of
  the `TagPicker` frame and corrected on this branch (`240c62633`): a `ColorSwatch` laid out with no height or no
  width (a `StackPanel` child given no extent, for example) drew its inner swatch at its bounds shrunk by 4 DIP
  with no guard, so inside out and up to 4 DIP outside its bounds, one DIP beyond the 3 DIP a region frame
  repaints around a control; when the swatch moved or went, those pixels stayed in the region frames (the frame
  verifier reported each frame of a glide). The inner swatch is now drawn only where the bounds leave it room.
  - The worker's figures (its logs read by the conductor): a swatch of 200 x 0 DIP drew 384 pixels beyond its
    bounds and the reach, one of 0 x 40 drew 64; both draw 0 after. Heights and widths of 2 and 7 DIP never
    left the reach. The picture of a swatch of 8 DIP or more is the same before and after (three hashes). A
    `StackPanel` with the layout transition, a `Button` above a swatch of no height, the `Button` taken out: 31
    frames verified with 31 reports before, 0 after, in Debug; the view equals a whole repaint at the end, in
    Debug and Release. `NewControls` passes in Debug; the catalog passes.
  - [x] The conductor's own build and runs (`205e47584`, 21 December 2026), the same in Debug and in Release:
    a swatch draws 0 pixels beyond its bounds and the reach at each of the nine sizes tried (0, 2, 7, 8 and 40
    DIP high or wide); the removal scene runs 31 frames with 0 reports and the view equals a whole repaint.
    `NewControls` and `Embedded` pass whole in both.
  - [x] Not done: a focused swatch at small bounds.
    - [x] Added by a worker and picked in the night of 23 to 24 December 2026 (`27f4ce784`): the walk of
      `TestSwatchStaysInsideItsReach` also draws each of the nine sizes focused (a swatch takes no focus by default:
      the test makes it focusable). No pixel lies beyond the bounds grown by the paint reach, and the focus mark is
      drawn at each size. A temporary fault (the ring 2 DIP further out) fails it by name. The conductor's own run on
      `c24e09083` is recorded with the drag after a lost left release (the tab drag picture, the gesture follow-ups).
  - Seen once by the worker under load, not looked into: the embedded program's frame attribution self-test
    ("the sampler takes samples inside preparation and composition") failed, then passed alone.
- Decided by the conductor on the night of 23 December 2026, while the developer was away, to confirm: kept as built
  (`D5` of `MotionTestGapsFollowUp_2026-12-23.md`). To cost, then to put to the developer: the `ColorSwatch` is not
  alone. The same worker measured, without correcting them, the controls of the motion catalog laid out at 0 x 0, 3 x 3
  and 7 x 7 DIP (a measure that runs by name only, `--test-small-bounds-paint others`): 65 of the (row, size) pairs
  draw beyond their bounds and the reach, because these controls draw parts of a fixed size whatever their bounds. At 0
  x 0, in pixels beyond: `Toggle` 622, `RadioButton` 418, `TabControl` 340, `Checkbox` 298, `Slider` 238, `MenuBar`
  169, `PageIndicator` 168, `Tree` 44, `ComboBox` 6 (18 at 3 x 3 for two variants), `ColorPicker` 2,992 (its inner
  parts keep bounds of their own), `Splitter` 12 at 3 x 3 only. The `NumericStepper`'s figure is the catalog's own
  bounds, not a fault. What it means: a control given less room than it draws paints over its neighbours today, in a
  whole frame as in a region frame; in a region frame the part beyond the reach is then not repainted when the control
  changes, moves or goes. An application that sizes its controls never sees it. Ways, none costed: say in the
  documentation that nothing is promised below a control's natural size (and keep the Debug verifier as the alarm);
  have a panel skip a child whose bounds are empty (covers the forgotten extent, changes what such a child shows
  today); grow the repaint extent of a control to what it draws (no change of picture, needs each control's natural
  size); or clip such a control to its bounds and reach.
  - Answered by the developer on 24 December 2026 ("yes document it and add in debug a user message display in front of
    the user explaining the problem and maximum information to fix it", then "Mark in the window"): built in
    `7833ce608`, `966aa35c9` and `94b725b2e`, corrected in `93e734947` to `cea204657`. The documentation says that
    nothing is promised below a control's size, and a Debug build of the library tells the developer with one message
    for the control's bounds and a mark in the window while it paints outside them. It sees `Toggle`, `Checkbox` and
    `RadioButton` today, nine of the pairs measured here. No control draws differently and a Release build is
    unchanged. `D5` of the plan of deferred tests has the detail, the review and what it does not see.
- [x] `TestGalleryTileCaptureAtOneHundredPercentMatchesTheSheet` (suite `Rendering`) failed under the sanitizer at
  "gallery StackPanel tile keeps the removed item's picture": on 22 December 2026 at `3673f36d9`, once in the whole
  suite and then alone three times out of three on a quiet machine, with no sanitizer report, while the suite passed in
  Debug and in Release. The check dates from 18 December 2026 (`17987f4ea`, the gallery tile of `W5.5`), and no round
  of the conductor had run `Rendering` under the sanitizer since. Corrected on 22 December 2026 (`d582a1a93`): a fault
  of the test's timing, not of the library.
  - The cause, proven by a probe before any change: under the sanitizer the 100 ms the test pumps after showing the
    sheet's window ended with 0 frames rendered (1 in the six other captures of the same run), so the panel had not
    been painted when the item was removed, and a panel rightly keeps a removed child's picture only once it has been
    painted with its glide on (`PaintExtentAccess::CaptureRemovedChild`).
  - The correction, in the test file alone and with no picture changed: after showing the window, the sheet's capture
    waits for the host's first rendered frame by condition (a redraw and a pump until the render count leaves 0; the
    test watchdog is the limit), where it only waited 100 ms. The placeholders' waiting, which starts at that first
    paint on a stopped clock, depended on the same paint.
  - The worker's runs: the test alone under the sanitizer, failing before and passing three times after; `Rendering`
    whole under the sanitizer and in Debug. In Release the whole suite failed once at another check of the same test
    (next bullet), then passed whole.
  - [x] The conductor's own run of `Rendering` whole under the sanitizer: it passes in the round on `8204e4d1d` (22
    December 2026), as it does in Debug there.
- [x] The same gallery test compares two captures of the sheet at 100% pixel for pixel, and failed once in Release on
  22 December 2026 (a worker's run, on the correction above; the suite passed whole at the next run): 37,544 pixels
  differ in the tile "Menu / Wrapped French names and distinct parent locations", where one menu row is drawn
  highlighted in the first capture and plain in the second (both crops are kept in the worker's evidence, seen by the
  conductor). The correction above cannot be the cause: in Release the first frame is rendered within the first pump,
  so its loop does not run. Corrected on 22 December 2026 (`82ccebebc`).
  - The cause, read in the failed run's own log: the test's diagnostic line says that the captured popup had row 0
    hovered, with the pointer at 633,198 and the popup at 180,180 to 636,356. The gallery shows each menu as a real
    popup window at that place of the screen, and a popup shown under a resting pointer takes its first hover from the
    pointer's position (`CreateMenuPopupWindow` in `src/Controls/DxUi.Menu.cpp`): the developer's pointer was inside it
    during the first capture only. The library does what it must; the test depended on something it does not own.
  - The correction: an internal test seam (`Detail::SetMenuPopupsIgnorePointerForTest`, declared in
    `src/Controls/DxUi.Internal.h` under the diagnostics switch; nothing public) under which a menu popup does not read
    the pointer for its first hover and the menu's one pointer route consumes pointer messages. Keys are untouched, and
    with the seam off the path is the one it was. The gallery's menu capture turns it on for its own scope and now
    fails by name when a captured popup has a hovered row.
  - [x] Seen failing first, by a probe kept out of the commit: with the seam off, a pointer move posted to the first
    sheet's popup gives the same 37,544 pixels in the same tile (the real pointer was elsewhere); with the seam on and
    the same message still posted, no row is hovered and the two sheets are equal.
  - [x] The worker's runs with the change: the test alone in Release and in Debug, `Rendering` whole in Release and in
    Debug, `MenuExitLifetime` in Debug. The conductor's quick checks pass on the tip that holds it (`9b262720d`).
  - [x] The conductor's own runs, in the round on `8204e4d1d` (22 December 2026): `Rendering` and `MenuExitLifetime`
    pass whole in Debug and under the sanitizer, and `MenuExitLifetime` in Release. Not done: `Rendering` whole in
    Release (it stopped there in another test, at a check that depends on time; that test passes alone). The
    focus-taking menu suites were not run with it: the seam is off there.
    - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
      checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and under the
      sanitizer.
  - [x] The gallery's combo list and focused text field captures, suspected of the same exposure: read on 22 December
    2026, not exposed. Both show their host window at -32000, -32000 (the tests' host window is created there and the
    gallery's `ResizeClientArea` sets that place again), so no pointer is over them; a `ComboBox` list is drawn inside
    its host. The menu capture is the one that moves its owner window onto the screen (120, 120), and it has the seam.
  - [x] The other suites, surveyed by reading on 22 December 2026 (a read-only pass over every place a test puts a
    window elsewhere than off screen; nothing was run). The library creates real windows for the menus and the native
    menu bar only; tooltips have no window of their own. No test outside the menu suite is certainly exposed: the
    others stay off screen, place their popup in the part of the work area away from the pointer, fail by name when the
    pointer is inside it, or assert nothing a pointer message changes. The two tests that failed under load on that day
    (`TestPointerPacingInputToPresentOnHardware`, `TestPointerContactsTouchAndMouseRaiseTheSameAutomationEvents`) keep
    their window off screen: a resting pointer explains neither.
    - Moved to the plan of older faults (`F16`) on 23 December 2026, by the developer's decision on older faults. Not
      established, one test of `main`: `TestAttachedComboBoxSentMouseHoverAndOutsideDismiss` (suite `ComboBox`) shows
      its window at 120, 120 on the screen and requires the hovered list row after a move it delivers itself and a
      message pump. A pointer resting inside that rectangle may receive a real move when the host releases the capture
      after the posted click; whether that move can arrive after the test's own is not established. The conductor
      confirmed the placement and the clause by reading; nothing was run. Low: it concerns a developer's machine with
      the pointer resting there.
    - Moved to the plan of older faults (`F16`) on 23 December 2026, by the developer's decision on older faults. Not
      assessed: the tests of the focus-taking `Menu` suite one by one (they show popups on the screen, and the seam is
      set by the gallery alone), the `InteractiveLease` tests, and menus opened indirectly (a `MenuBar` opened by a
      key).
- [x] The conductor's early proof round of 23 December 2026 on `b5c09d4fe`, in the verification folder, with up to two
  workers building meanwhile. Release: all fifteen suites pass (`Animation`, `Control` with its 2 capability skips,
  `NewControls`, `Accessibility`, `WindowHost`, `Grid`, `Tree`, `ComboBox`, `TextField`, `Theme`, `Tooltip`,
  `EditorControls`, `Rendering`, `Embedded` whole, `MenuExitLifetime`). Under the sanitizer: the same fifteen pass,
  `EditorControls` included, which had stopped at the 300 s limit in the round before; its slow test
  `TestRichCodeBlockVisibleRangeOfTheLargestLayouts` took 277 s this time, close to that limit. The round holds the tab
  gesture follow-ups, the fourth part of the reduced-motion gate, the `Grid`'s right release, the High Contrast
  follow-up and its tests, the host change corrections, the hovered fields' pure colours and the reduced-motion texts.
  It does NOT hold what was picked after it: the hovered fields' text colour and its follow-up, the dragged tab's
  lifted picture and the colour pairs test's correction; Release and the sanitizer are owed for those at the final
  round.
- [x] The final proof of this branch (the night of 23 to 24 December 2026), with no worker building. Its code tip is
  `a0fe3fe6a`: `main` up to pull request 417 (`4d995095c`, merged in with an ordinary merge, no conflict), the
  gallery's half-way pictures and the `Grid`'s lifetime at the end of its gesture. The nineteen suites that take no
  focus ran whole in each configuration: `Foundation`, `Embedded`, `Grid`, `Theme`, `Control`, `MenuExitLifetime`,
  `NewControls`, `EditorControls`, `TextField`, `MultilineText`, `ReadOnly`, `ComboBox`, `Tree`, `Tooltip`,
  `Rendering`, `Animation`, `Accessibility`, `WindowHost` and `InteractiveLease`.
  - Debug (the conductor's run in the integration folder): all nineteen pass, with no capability skip.
  - Release (the verification folder): all nineteen pass; `Control` records its 2 capability skips, the layout
    verification that only Debug builds hold, as in every Release round.
  - The sanitizer (the verification folder): all nineteen pass, with no capability skip and no sanitizer report but the
    expected one of the detection probe. No test reaches the 300 s limit: the slowest,
    `TestPerformanceFixturesAreDeterministicOnWindowHost`, takes 171 s, the twelve parts of the window-host motion
    catalog take 14 to 56 s each, and `TestRichCodeBlockVisibleRangeOfTheLargestLayouts` takes 16 s.
  - The seven quick checks (format, documentation tests, plan anchors, motion core, changelog, counted registry,
    setters) pass on `a0fe3fe6a` and again on `a0ef04820`, which adds the republished gallery and plan text only;
    `./validate.ps1 -CompilerFree` passes on `a0ef04820`.
  - The focus-taking suites, on a desktop while the developer was away (announced first, under the agreement of 14
    November 2026): before each start the machine had received no keyboard or pointer input for more than five hours
    (read, never simulated), and every lease ended with the foreground window, the focus and the pointer unchanged. The
    batch on `a0ef04820` (04:24 to 04:48): `NativeTextInput` passes in Release, under the sanitizer and in Debug;
    `MenuResources`, `MenuResourceScaling`, `MenuTextLayoutResources` and `Gallery` pass in Debug; `Menu` fails in the
    three configurations at one picture test. `Menu` alone with that test corrected (`ccb5cec1d`): it passes whole
    under the sanitizer and in the conductor's Debug run in the integration folder, and stops at the key-step test in
    Release and in Debug. `Menu` alone with that test corrected too (`d6a03871d`, 05:16 to 05:40): it passes whole in
    Release, under the sanitizer and in Debug, 142 tests each. Both faults are in tests and come from the row
    highlight's fade; the row of the focus-taking suites under the menu popup's highlight (`W5.4`) tells them.
  - After the proof's code tip the branch holds the republished gallery (`a0ef04820`), plan text and two commits that
    change one test file, `Tests/Controls/DxUi.Tests.Menu.cpp` (`ccb5cec1d`, `d6a03871d`: the two `Menu` tests above).
    No file under `src` or `include` changed after `a0fe3fe6a`, and only the `Menu` suite runs the changed tests, so
    the nineteen suites were not run again.
  - The twelve quiet runs of `TestVideoMemoryMessageOrdersPresentWholeFrames`: Taken on 24 December 2026 at 05:40 with
    no build, no test and no worker running: twelve Release runs, the test alone in a process of its own, of the
    program built from `d6a03871d` in the verification folder. 12 of 12 pass. Each run plays 68 orders, 34 on WARP and
    34 on the hardware adapter (here the NVIDIA GeForce RTX 5080), and every order of every run is "ok": 816 of 816.
    The four `HwndSwapChain` orders that failed while two workers were building pass each time. That points to the load
    of the machine during the earlier runs and does not prove it; the rule the test states is unchanged.
  - The closing checks: on `d6a03871d`, in the clean verification folder (24 December 2026, 05:43 to 06:00): the seven
    quick checks pass with a clean tree; `./test-consumer.ps1` passes (Debug, x64: the relocated exact-pin consumer,
    its rendering and the 10 rejected pin and build mismatches); the full `./validate.ps1` passes ("All validation
    passed.": the validators and the tooling tests). The commit that adds this record holds plan text only. The same
    checks are owed again on the tip that is pushed, as before every push.
  - After the proof, on 24 December 2026, in text only: the open points of the
    [audit remediation record](RedTeamAuditRemediation_2026-12-21.md) were handed to the plans that stay (`F26` to
    `F32` of the older faults, `T45` to `T53` and `D13` of the deferred tests; the record's last section says where
    each one is), so that the record can be archived with this plan. Its second correction of the core attach
    (`788d532de`), the one change it named as not reviewed, was reviewed independently by reading: no fault in the
    paths it corrects; a child that can still end on a host its panel has left, in a sequence that destroys a host
    inside a callback (`F31`); an older double release of a page (`F32`); paths no test reaches (`T53`). Two sentences
    were corrected for it, the conductor having read the code: the embedded hosting specification (which pages have no
    parent when they leave) and the fragment of that correction (what a leaving page reads of its `PageHost`).
  - On 25 December 2026 the developer decided to correct `F31` on this branch, before its merge ("Correct it now"):
    built in `01061f458`, `f5771596d` and `1dfd76d3f`, shown under the sanitizer before the correction and reviewed
    independently by reading. A joining control follows its parent at most four times in one attach and is then taken
    off any host its parent is not on; what an application sees of it is in the fragment of the attach correction and
    in `docs/upgrade.md`. `F31` of the plan of older faults has the record.
  - Not run that night, each needing the developer's word: any measurement on screen (the `FX4` menu receipt, `T42`), a
    push, a pull request.
  - The final proof was run again on 25 December 2026 on `1dfd76d3f`, the code with the correction of `F31` (after
    `f5771596d` no file under `src` or `include` changes, and under `Tests` only one include line in each of two
    programs that no suite builds, see the next point), in a clean detached checkout: the nineteen suites that take no
    focus, in the three configurations. Release (18:20 to 19:12) and the sanitizer build (19:13 to 22:04) pass all
    nineteen, each with the line `All 19 requested suites passed.` of `test.ps1`; the sanitizer's detection probe
    passes, no log holds a sanitizer report, and the whole `Embedded` suite is among them. Debug (16:34 to 18:19, while
    another agent built and ran its own full test round on the machine) passes eighteen: `Tooltip` stopped at
    `TestTooltipFollowsItsTargetBetweenDeadlinesInRealTime`, which waits 300 ms on the real clock ("nothing stays armed
    for a retired target"). The same Debug program then passed that test alone five times of five and the whole suite
    twice, and `Tooltip` passed in Debug through `test.ps1` in a round of its own (22:05 to 22:09): read as the load of
    the machine and not as a fault, and the correction touches no tooltip code. The format check and the motion core
    scan (26 of 26) pass in each round. A first round the same day on `cea204657`, the code before that correction, had
    passed all nineteen in Debug and in Release. The suites that take the focus were not run again, by the developer's
    decision of that day ("test will be later, if everything is done push and merge and move to done an keep a spec
    with all the information to test"): their last passes are of 24 December 2026 on older code, and [the plan of the
    suites owed](../WIP/FocusSuitesAfterPart2_2026-12-25.md) holds the runs to make on the merged code and what changed
    since.
  - The closing checks then found one fault, on the commit that moved the plans (`c8dcb9b55`): `./test-consumer.ps1`
    stopped at a compile error in `Tests/ConsumerModules/ConsumerModules.Tests.Driver.cpp`, which turns the Debug mark
    off through `DxUi::Diagnostics::paintBoundsMark` without including `<DxUi/Diagnostics.h>`. The line came with the
    mark (`966aa35c9`); only the consumer fixture compiles that file, and the fixture had not been run since. The
    commit that adds this line includes the header there and in
    `Tests/Embedded/Embedded.Tests.RichPreparationBenchmark.cpp`, a probe built by hand that has the same line. No
    suite builds either file, so the proof above stands as run. The quick checks and the full `./validate.ps1` passed
    on `c8dcb9b55`; the three passed on the commit that adds this line (`e2968f465`), and are run once more on the last
    commit before the push: the pull request has their result. The probe, compiled once in Debug, stops at an older
    fault of its own that `main` has too: `F36` of the [plan of older
    faults](../WIP/OlderFaultsFollowUp_2026-12-23.md).
- [x] At the close, in the pull request of this branch ("archive with all this code when it will be merge", the
  developer, 22 December 2026; the conductor's reading of these words): this plan and the red-team audit remediation
  move to `Specs/Plans/Done/` and leave the WIP index, each once its open points are closed or handed to a plan that
  stays (the audit simplifications plan, the compositor plan, the remaining work ledger). The audit simplifications
  plan stays under WIP and merges with this code, as the next to run.
  - Done on 25 December 2026, in the commit that adds this line: both plans are under `Specs/Plans/Done/`, their rows
    moved from the WIP index to the Done index, and the links to and from them follow. Before it the developer answered
    every decision taken in their absence (`D1` to `D13` of the plan of deferred tests, 24 and 25 December 2026), had
    the older fault `F31` corrected on the branch ("Correct it now"), and put the suites that take the focus after the
    merge ("test will be later"). What stays under WIP: the suites owed on the merged code (to run first), the audit
    simplifications (next to build), the older faults, the deferred tests, the scroll rectangle, the compositor plan
    (hold), the motion polish plan and the remaining work ledger.

### An audit of this branch (21 December 2026)

An audit of the branch against `main`, made outside this plan's work on 21 December 2026, lists eight findings and
four simplifications. The developer decided the same day ("Yes, verify and fix"): each finding is verified
against the code first, and those that hold are corrected in part 2, each with its test. Rewriting the branch's
history is NOT part of that decision. Two read-only verifiers gave their verdicts the same day. Nothing was built
or run for them: no crash below was reproduced. The conductor read four of the places and the failure policy's
text, which agree. "Old" means that the code is on `main` too.

Later the same day the developer had this audit and a second one, of `main` (eight findings in the manuscript
page flow, the paper heading, the hidden release of a window, the SVG lengths and the YAML front matter), merged
in one file, [Red-team audit remediation](RedTeamAuditRemediation_2026-12-21.md), and decided that all of it is
corrected before this plan goes on ("fix all that before continuing the plan"). That file holds the audits' texts
and each finding's status from now on; the list below stays as the record of the first verification. Work of
this plan already in flight then (the reduced-motion policy's first two slices) finishes and is integrated after
the corrections.

- [x] Measurement files: the branch added 127 files in a folder of this plan under `Measurements` (700,829 lines; one
  receipt of 692,108 lines, about 9.6 MB). Counted by the conductor: true. `main` tracks 12,576 measurement files, one
  of 12.4 MB and one receipt of 9.6 MB among them: keeping evidence in the repository is its practice, and the
  conductor recommended to keep these. The developer decided on 22 December 2026 to take them out and to rewrite the
  branch's history ("Yes, remove them"). Done the same day, on a branch that was never pushed: the folder is in no
  commit of the branch any more (338 commits ahead of `main` where there were 350: the twelve that only added receipts
  are gone; the 332 others that changed keep their author, dates, message and their change outside the folder, checked
  commit by commit; the tip differs from the old tip by the 127 deletions alone). Kept outside git: see "Measurements"
  at the top of this plan. Three changelog fragments and one test comment that pointed at the folder no longer do.
- [x] The `Grid` rows glide's stale record: corrected already (`fa728435d`). The audit's three cases are covered
  by the code, and two of them by a test. The audit's own fix (forget the record at each landing) is not needed
  and would lose a correct glide.
  - [x] One more pass of the test for the third case: a second change right after a landing by a disable.
    Corrected (`6413dda5b`): the test in `Embedded.Tests.GridRowGlide.h` now lands the first glide by disabling and
    enabling the `Grid` and changes the data again with no paint between. It passes with no source change (4 region
    frames, 0 whole, 7 rows drawn where they were, 0 jumped).
- Application code inside a repaint request, then a control used with no lifetime check. On an embedded host
  only: a window host only marks a region.
  - [x] Holds, new: `Tree::LandHoverFills` (a reset of the host's interaction state during a hover fade; the
    function has no lifetime check) and, in part, `Tree::MoveHoverFill` (a release that reads the control; a
    very narrow reach).
    Corrected (`1ff0a03a3`): the hover landing is the last thing done, under a lifetime token, and
    `InvalidateHoverRows` checks before each row; the same commit guards the callers of the two selection look
    landings, which the audit did not name. Five tests each gave one use after free under the sanitizer before, none
    after.
  - [x] Holds, new: `TabControl::LandReorderGlide` asks for a repaint, then its release reads the control. It is
    reached from many ordinary setters while tabs glide. `CancelTabReorderDrag` holds too, wider than the audit
    says: about a dozen callers go on with the control unchecked (`SetEnabled`, `SetVisible`, the tab setters,
    `ClearChildren`, `RemoveTab`, `AddTab`, `SetBounds` and others), its glide back can run the application
    too, and its last repaint request, with a drag preview shown, is old.
    Corrected (`7cd976d58`): the landing and the cancel with no glide back ask neither a repaint nor a tick, their
    callers repaint and check their lifetime, and the glide back holds a lifetime token. 42 of 44 cases were a use
    after free before, 0 after.
  - [x] Holds, old in shape and widened here: `TabControl::Tick` reads its motion block after
    `TickDragAutoScroll`, which can run the application twice (the reorder update, then the header's repaint).
    Corrected (`7cd976d58`): `Tick` and `TickDragAutoScroll` hold a lifetime token. The auto-scroll gave 11 sanitizer
    reports before; 6 of 6 ticks retired with no report after.
  - [x] Holds, new: `TagPicker::LandFrameMotion` and `TagPicker::OnHidden`, in a window of one frame, while a
    hover change waits for its tick.
    Corrected (`7cd976d58`): a landing takes the hover with no repaint and `OnHidden` checks its lifetime. 22 sanitizer
    reports before, 0 after.
  - [x] Does not hold: `TabControl::TickReorderGlide` (the lifetime is checked, and only the control's own
    `Tick` frees the block) and the menu content's `OnEnabledChanged` (a menu popup's host is always a window
    host, and nothing disables a menu's content).
  - The way of the correction, as the `Grid`'s: a landing asks for no repaint where its cause repaints the
    whole control; a lifetime check elsewhere.
- Unbalanced pairs and `catch (...)`:
  - [x] Holds: four `catch (...)` in the library's sources, which the failure policy prohibits everywhere
    (`Specs/Core/Core_FailureHandling.md`, "Unexpected exceptions and noexcept"): the failed row text (new), two
    in the compositor layers file and one in the Markdown syntax file (old). `CaptureRemovedChild` (new)
    catches an allocation failure by name and goes on: the same breach.
    Corrected (`7cd976d58` the failed row text, `6413dda5b` the layers and the Markdown syntax file, `46fb99c70`
    `CaptureRemovedChild`): no `catch (...)` is left under `src` and `include`; an allocation failure enters
    `Failure::FailAllocation`, and the Markdown slice handler catches `std::exception` by name. The same breach in
    `BeginLayoutGlide` and `CommitLayoutGlide`, found while correcting, is corrected too (`e560d2ee0`). No test could
    fail first.
  - [x] Holds, test-only code: the texture mapped with no guard in the layers' record for tests, and the same
    shape in `PaintElsewhere`, which the audit missed.
    Corrected (`6413dda5b`): the textures of `RecordLayer` and `PaintElsewhere` are unmapped by a `wil::scope_exit`. No
    test could fail first: every normal path was balanced.
  - [x] Holds in part, old: the three clips of `Tree::Paint` and the clip of the menu content's paint have no
    guard, but every normal path is balanced. The convention is a `wil::scope_exit` right after the push.
    Corrected (`1ff0a03a3` the `Tree`, `6413dda5b` the menu content): each clip is popped by a `wil::scope_exit`. No
    test could fail first. The run of the focus-taking `Menu` suite for the menu's clip is still owed.
    Paid since: the suite `Menu` passes whole in the three configurations in the final proof of this branch (24
    December 2026).
  - [x] Does not hold: the page transition's paint at the host's scale (its callers restore by a scope guard).
- A row run's count:
  - [x] Holds, new: `Tree::Paint` and the `Tree`'s accessibility record take the count unclamped. The public
    header says that the count is in [1, maxCount], so a larger one is the application's breach; the `Grid`
    clamps it anyway, with a test. Found beside it: in an expansion glide, rows past the span's end ask one
    call per row, against the specification's "once per run".
    Corrected (`1ff0a03a3`): both cut the count to the rows asked, and the paint of an expansion glide asks for the
    rows of all its bands. A model answering `SIZE_MAX` made 12 calls in one paint before, 1 after; a glide frame made
    up to 10 calls for 3 runs before, at most 3 after.
  - [x] Holds in part, decided by the developer on 23 December 2026 ("Yes, document it"): prepared accessibility rows
    together with row availability was a combination the contract did not define (a pending row's name comes from the
    prepared source). The audit's fix is wrong: the snapshot must not touch the live model. The contract now says it,
    with no change of behaviour: such a model is published from its prepared source alone, the `Tree` adds neither
    state text and raises no Name change for a row's change of state, and the model writes the state into its prepared
    rows (the row's text, or its badge text, read as the item's status) and replaces the source when it changes.
    - [x] The texts, on 23 December 2026: the accessibility specification (the rule, beside the `Tree`'s row
      availability, and a sentence in the prepared source's section), the controls specification (beside the focused
      row's announcement), the guide (two places), the comment of `ITreeRowAvailability` in the public header, one
      changelog fragment.
    - Read by the conductor in the code: the record takes the prepared source and asks for no row state; a replaced
      source is published as a change of the `Tree`'s children; `Tree::NotifyRowStatesChanged` marks the `Tree`'s
      record, so the next publication takes the source again. A second reader does apply the state text with a prepared
      source (`AccessibilityProvider::ResolveTreeItemData`): it serves the actions (focus, selection, expand and
      collapse, scroll into view), which use the row's identity and structure and not its text, so no client reads two
      different names.
    - [x] A test pins the combination since 23 December 2026 (`d2f9addbf`, "Pin what UI Automation reads from a Tree
      with prepared rows whose rows load later"; tests only, built by a worker, on the embedded host): with rows
      reported Pending, Failed and Ready, each item's Name and ItemStatus are the source's text and badge text, the
      state texts appear nowhere and the publication asks the model for no row state; a source replaced before
      `Tree::NotifyRowStatesChanged` is what the next publication reads, with no `NotifyDataChanged`; and the focused
      item's arrival raises the Tree's structure change and no Name change, where the same scene without prepared rows
      raises exactly one Name change and no structure change. So the texts written on 23 December 2026 hold as they
      are. Read by the conductor in the worker's logs: the first two clauses each fail by name against a temporary
      change of the library; the third rests on the contrast scene, with no temporary change. The group passes in
      Debug, in Release and under the sanitizer there. The conductor's own run on the tip with the test, in Debug, on
      23 December 2026: `Accessibility` and `Tree` pass whole and the two embedded groups of the prepared rows
      (`--test-prepared-tree-accessibility`, `--test-prepared-tree-events`) end with no failure, with the same two
      event counts. Not done: the same on a native window.
    - The same test on a native window is deferred to the plan of deferred tests (`T30` of
      `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026, by the developer's decision ("user visible only").
      Nothing else is left of this finding.
- Kept when hidden or at a device change:
  - [x] Holds, new, the first to correct: a panel's pictures of removed children across a device change. It is
    worse than the audit says: remove a child, replace the device, remove another child before the first
    picture is dropped; the one shared context moves to the new device, and the first picture, of the old
    device, is drawn on it (that the frame then fails is inferred, not tested).
    Corrected (`46fb99c70`): `TickLayoutGlide` and `CaptureRemovedChild` drop every picture of the old device, one not
    yet recorded too. In the three orders tested 9 or 10 frames of some 36 failed before, none after.
  - [x] Holds, new: the walk for a hidden window's pictures misses a collapsing `Expander`'s content (up to
    16 MiB per holder while the window is hidden).
    Corrected (`46fb99c70`): `FindUnseenPictures` enters the content of an `Expander` that is collapsing. A hidden or
    minimized window held 107,536 bytes of its picture before, 0 after.
  - [x] Holds in part, new: the motion blocks of a `Tree` (about 616 bytes) and of a `ComboBox` (about 296; sums,
    not measured) are kept longer than needed when their fading rows are out of view. They are not leaked:
    freed at the next tick or with the control. `Expander::OnHidden` leaves only a stale `IsVisible()` on its
    content.
    - [x] The `Tree`'s block. Corrected (`a7d2bfc08` the hover fills and selection looks, `28a9f8347` the turning
      chevrons): a motion the last paint did not draw asks one tick at its settle, which lands it unseen and frees the
      block (624 and 632 bytes freed in the tests, held before).
    - [x] The `ComboBox`'s block. Corrected (`69818a690`): the same one tick at the settle; 296 bytes, held before, are
      freed at 224 ms.
    - `Expander::OnHidden` still leaves a stale `IsVisible()` on its content, on purpose: correcting it would ask a
      repaint from a hidden control, which the rules for this code exclude.
- [x] The frame verifier's paints: holds in part, new, in diagnostics builds only. `Tree::Paint` and
  `ComboBox::PaintOverlay` do not guard their writes as `Grid::Paint` does. Both visit the same rows as the
  frame and write the same values while the clock reads the same, so no test with a stopped clock fails first:
  the correction restores the convention, and says so.
  Corrected (`69818a690` `ComboBox::PaintOverlay`, `1ff0a03a3` `Tree::Paint`): a verifier's paint writes none of the
  control's state and asks nothing. The `ComboBox`'s test passes on the old code too (a guard); for the `Tree` a test
  failed first (1 row request from a verifier paint before, 0 after).
- Small things:
  - [x] Holds, old: the `TextField`'s accent bar is inverted below 8 DIP of width and outside the bounds below
    4; the `ComboBox`'s accent is inverted in height (its width is the open small-bounds point above).
    - [x] The `TextField`'s bar and the height of the `ComboBox`'s accent. Corrected (`69818a690`): nothing is drawn
      where there is no room.
    - [x] Still open, on purpose: the width of the `ComboBox`'s accent, still right of the bounds at widths of 0 to 3
      DIP. It belongs to the open small-bounds point of this plan ("To cost, then to put to the developer"). Reconciled
      on 23 December 2026: carried by the bullet on small bounds under the checks owed, which holds the question for
      the developer.
    - [x] Closed on 24 December 2026: both points are ticked, and the width of the `ComboBox`'s accent at 0 to 3 DIP is
      carried by `D5` of the plan of deferred tests (a control laid out below its natural size: kept as built, for the
      developer to confirm).
  - [x] Does not hold: the snapshot's byte count (a wrapped count cannot pass the size check) and the menu
    slider's thumb at its first move (a dead branch: the thumb is always set first).
- The four simplifications (one shared set of keyed motion slots for the six row fades, one shared rows glide for the
  `Grid` and the `Tree`, one motion box in place of sixteen deleters in the public header, the Windows includes of the
  public headers) are not part of this plan: none is started. The developer decided on 22 December 2026 that they wait
  and must not be forgotten: they are, with the three on `main`, the HIGH PRIORITY plan
  [audit simplifications](../WIP/AuditSimplifications_2026-12-22.md), the next to run after this branch merges. The shared
  rows glide is the "not factored" point under `W5.5`, which goes with it.
- [x] The proof of the corrections on the merged tip (22 December 2026, no worker building). Round a on `b8b32e3aa`:
  `Foundation`, `Grid`, `Accessibility`, `Animation`, `Control`, `NewControls`, `Rendering`, `WindowHost`, `Tree`,
  `ComboBox`, `TextField` and `EditorControls` pass in Debug and in Release; `Control`, `NewControls`, `WindowHost`,
  `Tree`, `Accessibility`, `ComboBox`, `TextField`, `Grid` and `Animation` pass under the sanitizer, as do the sixteen
  rich text tests the corrections added or changed, run on their own there; the tooling tests pass. `Embedded` stopped
  in the three configurations at one older check of its unseen motion group, which still expected no request at all
  from a `Tree` chevron out of view, where the correction and the two specifications now give it one tick at its
  settle. The suite stops at its first failed check, so the rest of it had not run. The worker of that correction had
  run its own group of `Embedded`, not the suite. The two older tests were brought to the contract (`3673f36d9`, tests
  only: no frame request beyond the one before the tick that finds the chevron gone, one deadline at the settle, 419 ms
  after the change in the run, and the tick there landing it with nothing left requested). Round b on `3673f36d9`:
  `Embedded` passes whole in Debug, in Release and under the sanitizer. Round c on the same tip, for the suites the
  first two did not run: `Theme`, `MenuExitLifetime`, `MultilineText`, `ReadOnly` and `Tooltip` pass in the three
  configurations and `Foundation` passes under the sanitizer. `Rendering` FAILS under the sanitizer at one check of the
  gallery sheet test (the `StackPanel` tile keeps no picture of its removed item), with no sanitizer report: it is not
  one of the corrections' tests, its cause is not yet known, and it is the last bullet of the checks owed across items.
  The suite stops there, so the tests after it in `Rendering` have not run under the sanitizer. Not covered: the
  focus-taking suites (the `Menu` suite for the menu content's clip guard among them), the whole `EditorControls` suite
  under the sanitizer (its slow test outlives the watchdog there), and the full validation, which runs before a push.
- The verdicts in full (lines, reach, the correction proposed for each) are the conductor's working files, not
  in the repository. Corrections: one worker per source file, each with its test first; those in the control
  files come before the reduced-motion policy's slices 3 to 6, which edit the same files.
  - [x] Started on 21 December 2026, three workers: the `TabControl` and the `TagPicker` with the failed row
    text's handler (`DxUi.Controls.cpp`); the `Tree` with its accessibility record (`DxUi.Tree.cpp`,
    `DxUi.Accessibility.cpp`); the panel's pictures with the hidden walk and the `Expander`
    (`DxUi.PanelLayoutGlide.cpp`, `DxUi.PageTransition.cpp`, `DxUi.Expander.cpp`), which also takes the weak
    shape of the panels' `LandLayoutGlide` recorded under `W5.5`.
    Corrected (`7cd976d58`, `1ff0a03a3`, `46fb99c70`, and `e560d2ee0` for the explicit argument of `LandLayoutGlide`;
    the `Tree`'s motion block, which its worker did not reach, by `a7d2bfc08` and `28a9f8347`). The `Expander`'s stale
    visibility is left on purpose, as said above.
  - [x] To follow: the `ComboBox` and the `TextField`; the layers file, the menu's clip, the Markdown syntax
    file's handler and the `Grid`'s test pass.
    Corrected (`69818a690` the `ComboBox` and the `TextField`; `6413dda5b` the layers file, the menu's clip, the
    Markdown syntax file's handler and the `Grid`'s test pass). Still open beside them, as said above: the width of the
    `ComboBox`'s accent, and the run of the `Menu` suite.
    Settled since: the accent's width is `D5` of the plan of deferred tests, and the suite `Menu` passes whole in the
    three configurations in the final proof of this branch (24 December 2026).
  - Seen on 22 December 2026 while this section was reconciled with the remediation record (each open bullet was
    matched to its correction, its commit checked to be in the history and the source looked at), not from the audit
    and not changed: the glide back of `TabControl::CancelTabReorderDrag` reads the control after releasing the pointer
    capture, with no lifetime check between. On an embedded host the release reaches the embedding window's procedure
    (`WM_CAPTURECHANGED`), which is the application's: one that destroys the control there would be read after it. The
    shape is old and general (every control that releases a capture and then reads itself has it), and the reach is
    very narrow. A rule for it belongs to the input specification, not to this branch: to put to the developer with the
    other low points, not started.

## B — Compositor (moved)

Moved whole on 22 December 2026 to the [compositor plan](../WIP/PerformanceAndMotionCompositor_2026-12-22.md), on the
developer's decision ("Yes, split B"): `W5.9` (compositor layers, rest), `W9.8` (layer caps), `W5.10` (independent
scrolling) and `W5.11` (compositor animations), with two points of this plan that need them (the snapshot bytes of
`W5.6` against the `W9.8` cap, and slice 4 of the tab drag picture). What this branch built of `W5.9`, the corrections
of the third review of its slice 1, stays on this branch and is recorded there; its suite, `WindowHost`, passed whole
in Debug, in Release and under the sanitizer in the proof round of 22 December 2026.

## C — Not started

- [x] **W5.14 Reduced-motion policy.**
  - **Closed** at the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
    checks owed): every row below is ticked. What the item leaves open, and where it is kept, is in the Implementation
    record at the end of this plan.
  - **Moved whole from part 1.**
  - **Why**: each control tests `theme.reducedMotion` itself, and the only behaviour is "remove", so a page change
    loses its spatial cue entirely.
  - **Change**: `MotionPolicy` becomes the single policy object read by `MotionValue`, with modes `Full`, `Reduce`
    (spatial motion becomes a `curve.fade` cross-fade; loops rest) and `Remove` (instant).
    `ThemePalette::reducedMotion` maps to `Remove`, keeping today's semantics; an application selects `Reduce`
    explicitly. The policy, its tokens and the guideline land together (`A11`).
  - **Gate**: `FX11` under `Remove`: 0 ticks; under `Reduce`: 0 non-zero transforms or offsets in any frame and ticks
    only for the fade duration; a tooling test finds 0 direct `reducedMotion` reads outside the policy; harness gallery
    capture of a `Reduce` page change at frozen progress 0.5.
  - **Needs**: `W5.1`, `W5.4`. **Size**: S.
  - Started on 21 December 2026 with a design pass that reads only: the inventory of the direct reads (70 lines
    in 20 files on that day, 26 of them in the `Tree` and 13 in the `Grid`), the smallest public change for both
    hosts, what `Reduce` shows for each motion, how the gate is counted, the High Contrast differences laid out
    for the developer, and slices that do not collide. The `PageHost` already has a `Reduce` cross-fade, reached
    only through a test seam. No code until the two rows glides' corrections are on the branch (the same files).
  - [x] The design (21 December 2026, read only; its main claims checked by the conductor in the code; kept with
    the conductor's working files):
    - The 70 lines by what they decide: 4 are the policy itself, 29 a spatial motion (17 in the `Tree`, 5 in the
      `Grid`), 16 a state fade, 9 a loop, 12 no motion decision (declarations, comments, a debug copy, a test
      seam, the write from the system setting, the change detection in `SetTheme`). The embedded host reads it
      nowhere. About 100 more places read it through `HostMotionPolicy`, `MotionLandsAtOnce`,
      `StateChangeLandsAtOnce` and `ResolvePageTransitionMode`.
    - The type: public `MotionMode` (`Full`, `Reduce`, `Remove`) and `MotionClass` (`Fade`, `Spatial`, `Loop`);
      `MotionPolicy` keeps `reducedMotion` first and gains the form reduced motion takes, `Mode()` and
      `Allows(MotionClass)`. `ShouldAnimate()` answers false under `Reduce`, so a caller not yet moved lands as
      under `Remove`. Every existing `MotionPolicy{b}` compiles unchanged. A motion's class comes from its token:
      `spring.micro` and `curve.fade` fade; `spring.spatial`, `curve.page` and `spring.control` are spatial;
      `curve.loop` and `curve.blink` loop.
    - What `Reduce` shows: every state fade kept on its own token; the `PageHost` and the `TabControl` page
      change as a cross-fade (both pictures exist already); everything else spatial lands at once (knobs, thumbs
      and chevrons, the selected dot and tab, the panels' and the `Expander`'s glides, the two rows glides, the
      `Tree`'s expand and collapse, smooth scroll); loops rest (sweep, spinner, marquee, placeholder pulse, caret).
    - The gate: `FX11` gains a `reduce` and a `remove` form. `Remove`: 0 ticks in every window. `Reduce`: a new
      diagnostics counter of paints that draw at a motion offset or transform reads 0, the motion probe records
      0 spatial or loop starts, and the ticks are bounded by the longest kept fade plus one. The scan for direct
      reads extends the motion core's tooling test; at the end two writes stay allowed (the system setting, a
      test seam). A `Reduce` `PageHost` tile at 0.5 joins the gallery.
    - Slices: (1) the type, changing no behaviour; (2) the scan, with today's reads allowed as "later"; (3) the
      reads outside the `Grid` and the `Tree` routed through the policy; (4) pages under `Reduce` and the tile;
      (5) fades kept under `Reduce`; (6) the `Grid` and the `Tree`; (7) the counter and the gate; (8) the
      normative texts, the tokens and the guideline.
    - [x] Slices 1 and 2 are on the branch since 22 December 2026, integrated once the audit corrections were proven:
      `6b1e3d41c` (the type) and `d23d79b15` (the scan). They touch no file of the `Grid`, the `Tree` or the compositor
      layers. Until slice 5, `Reduce` shows as `Remove` does.
      - The type: public `MotionMode` and `MotionClass` in `include/DxUi/FrameRuntime.h`, the field
        `ThemePalette::reducedMotionForm` (`Remove` by default, read only while `reducedMotion` is on) and the header
        capability `DXUI_HAS_MOTION_MODES` in `include/DxUi/DxUi.h`; one fragment. Read in the worker's logs: its three
        new tests (`TestMotionPolicyModesAndClasses`, `TestMotionValuesUnderReduceFollowTheirClass`,
        `TestButtonHoverLandsAtOnceUnderReduce`) did not compile before (the policy header did not exist: a weak
        "before") and pass after in Debug, in Release and under the sanitizer; `Animation`, `Control`, `NewControls`
        and `Embedded` pass whole in Debug on its base. Its experiment: with every reduced theme forced to `Reduce`,
        the suites `ComboBox`, `Control`, `EditorControls`, `Grid`, `NewControls`, `Tooltip` and `Tree` pass unchanged,
        and `Animation` fails only in the test of the policy's own mode: `Reduce` shows as `Remove` does.
      - The scan: kind `R` of the motion core's tooling test, 11 of 18 before its code and 18 of 18 after. On the
        merged tip it finds 43 functions and 60 places, exactly its allow list: the audit corrections added no direct
        read of reduced motion.
      - The independent review (22 December 2026, read only; the conductor checked its first two faults and its first
        weakness in the code). Its verdict: changes are needed first.
        - [x] Fault, new, corrected (`af0363876`): `Reduce` did not show as `Remove`. The motion core asks the class of
          a motion's token, so a path with no outer gate played under a `Reduce` theme: an application's `SetOpacity`
          with a fade token faded, and its `SetRenderTransform` with a fade token or the micro spring moved the
          control. A fade already running when the theme turned to `Reduce` played to its end, where `Remove` lands it
          at the next tick. The fragment and the public `PropertyMotion` comment said otherwise. The correction: a
          policy built from a theme takes the `Remove` form (`Detail::ThemeMotionPolicy`, the one place that decides
          it); the field is kept and documented as not read yet.
          - The tests, each failing on the base (logs kept by the worker, read by the conductor). Window host: an
          opacity set under a `Reduce` theme showed 1 for a target of 0.5 and asked for every frame, now shows 0.5 and
          asks nothing; a render transform, with the fade curve and with the micro spring, showed 0 for a target of 40,
          now 40; a `Button` hover in flight at 0.499 when the theme turns to `Reduce` went on to 0.597 at the next
          tick where `Remove` gives 1, now 1 under both, nine fields compared. Embedded host: the same three effects
          showed 1, 0 and 0 with a frame asked, now 0.5, 40 and 40 with none.
          - One older expectation changed with it: the mapping test asserted that a theme gives a `Reduce` policy,
          which is what the correction removes; it now asserts `Remove` or `Full`. The rows on the policy type itself
          are untouched.
          - Found on the way: with the constant form inlined into its callers, the Release build stopped in the
          compiler (MSVC 14.52.37025, internal error C1001 in the `Tree` and `ComboBox` sources at link-time code
          generation, then LNK1000; twice, the same address; not memory). Two other ways to write the line stopped it
          too. The function is therefore marked not to be inlined, with a comment that says why and when to drop it.
          Its cost (one call for each policy built) is not measured.
          - The worker's runs: `Animation`, `Control` and `NewControls` whole in Debug and the four `Embedded` groups
          (render effects, control motion, unseen motion, animation request) before the marking was added; on the final
          commit `Animation` whole in Release and the new and the mapping tests in Debug and under the sanitizer. The
          conductor's quick checks pass on the merged commit.
          - [x] The whole suites again after the marking, and a Release build of the merged tip with the two routing
            changes that follow: done in the conductor's round on `f72235280` (its result is under slice 3, below). The
            Release build ends with no internal compiler error and the 13 suites pass in Release and in Debug.
        - [x] Fault, new, corrected (`a62625a3d`): the scan allowed a function by name and never compared the number of
          its reads: the reviewer added two reads to `Grid::Tick` and got 0 findings, removed one and got 0 too. Each
          allowed function now has a count, compared exactly: more reads is a finding, fewer says that the list is
          stale, so the list can only shrink (43 entries, 60 reads, 0 findings on the tip). A read inside a function
          template gets that function's name; `reducedMotionForm` and a read through a qualified name are hits; the
          shape of the list's file is checked when it is read. Eight new controls in the tooling test, each failing on
          the old code (18 of 26) and passing after (26 of 26, run by the conductor on the merged tip too); the worker
          ran the whole tooling list once. Still wrong in the naming, by the worker: an operator function goes to the
          function before it, a return type with parentheses inside its angle brackets gives the wrong word, a member
          defined inside its class goes to the class.
        - [x] Owed before any pull request, with the normative texts of this item: the documentation of the public
          addition (`docs/upgrade.md` for the additive surface and the structure that grew, the consumer fixture of the
          API revision, `docs/controls.md` for the `PropertyMotion` sentence, the theme and the controls
          specifications, the motion note of the tokens). Done on 23 December 2026 (`1df24aba1`): `docs/upgrade.md`
          lists `reducedMotionForm` and `MotionPolicy::reducedForm` among the structures that grew and the additive
          surface, and the consumer fixture of the API revision asserts them. Read by the worker and already right: the
          `PropertyMotion` sentence of `docs/controls.md`, the theme and the controls specifications, the motion note
          of the tokens. The fixture was compiled alone (the compiler's syntax check, exit 0), not linked or run:
          `test-consumer.ps1` installs packages from the network, which a worker may not do, so it is owed by the
          conductor before a push.
        - [x] Weakness, corrected (`af0363876`): the new field sat before `rainbowMode`, where `docs/upgrade.md` says
          that grown public structures gain fields at their end. It is now the last field of `ThemePalette`. No
          positional or designated initialisation of the structure was found in the library, the tests, the tools, the
          samples or the documentation.
        - For the change that makes the controls follow `Reduce`: the class must come from the call, not only from the
          token (a render transform is a movement whatever its token; the `Slider`'s thumb grows on `spring.micro`); a
          movement running when the theme turns to `Reduce` lands at the next tick while a fade goes on;
          `MotionPolicy::ResolveProgress` lands under `Reduce` even for a fade. Added by the worker of the first
          correction: a clip is a movement too, only an opacity is a fade; `AdvanceAndRepaint` applies one policy to
          all the fields it advances, so the class has to come from each field; the places that build a policy from the
          flag alone drop the form; `Detail::ThemeMotionPolicy` reads the form again there, loses its marking, and the
          Release build is checked; the tests of the first correction assert today's behaviour and their fade cases
          change then.
        - Left as remarks: `include/DxUi/DxUi.h` now includes all of `include/DxUi/FrameRuntime.h` (one of its names
          could clash in an application that writes `using namespace DxUi`); a function that takes over an allowed
          function's name in the same file inherits its allowance; the scan cannot see a read through a qualified name,
          a macro, a structured binding or a member pointer.
        - Holds, by the review: the theme change detection may ignore the form (loops land under both forms and a theme
          change always invalidates); no comparison or hash of a palette exists; the token table is complete; both
          hosts get the same policy.
      - [x] The suites on the merged tip in the three configurations: Release and Debug pass in the conductor's round
        on `f72235280` (under slice 3, below), and `WindowHost` and `Embedded` pass under the sanitizer in the round on
        `8204e4d1d`. Owed: `EditorControls` under the sanitizer, which stopped again, in that round at the 300 s limit
        of `TestRichCodeBlockVisibleRangeOfTheLargestLayouts` (a test of `main` that takes 214 to 235 s in Debug): a
        run with a longer limit, at the proof.
        - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
          the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
          under the sanitizer.
      - [x] Owed: the suites on the merged tip in the three configurations, with the next round.
        - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
          the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
          under the sanitizer.
    - [x] Slices 3 to 8.
      - [x] The reads of the `Grid` and the `Tree`, taken by the conductor out of slice 6 so that they run beside slice
        3 (`af5a499f4`, 22 December 2026). Their 39 direct reads of reduced motion (13 in the `Grid`, 26 in the `Tree`)
        now ask the policy, each for one class: a fade (the selection looks, the hover fills, the sort glyph, the
        scrollbar's hot colour), a movement (the rows' and the expansion's glides, a chevron's turn, the scroll and the
        pan) or a loop (the placeholder pulse). Where a policy was built from the flag for the scroll core, the host's
        policy is passed. `Tree::StateMotion` covers movements and fades at once and asks whether anything animates,
        with a comment: to split by class when the controls follow `Reduce`.
        - No behaviour change: a theme's policy takes the `Remove` form (the first correction above), so each class
          answers as the flag did. The motion catalog prints the same line before and after (86 rows in three themes,
          246 runs, 0 failed; 84 rows disabled in mid-motion, 0 failed).
        - The scan, test first: with the 25 entries of the two sources taken out of the allow list and no code change,
          the tooling test fails (23 of 26); after, 26 of 26 with 18 entries and 21 reads left, all outside the two
          sources (the conductor's run on the merged tip too).
        - One small difference: the `Grid`'s paint, the `Tree`'s paint and the collapse picture's paint build the
          policy once, so a theme changed by a model callback inside that same paint is seen by the next paint, not by
          the later reads of that one.
        - The worker's runs: `Grid`, `Tree`, `Animation` and `Accessibility` whole in Debug; `Grid` and `Tree` in
          Release; the three `Embedded` groups (control motion, unseen motion, animation request) before and after.
          `Control` whole in Debug failed once, at `TestButtonPreparedIconTextLayoutMatchesDrawTextW` ("the hovered
          capture, its fade landed, contains the underline pixels"), in code this change does not touch and with other
          builds running; the test passes alone and the suite passed whole at the next run. To watch in the next round.
        - [x] The conductor's Release build of the merged tip (`af5a499f4`, 22 December 2026, in its own checkout): it
          completes with 0 warnings and 0 errors, and the compiler's internal error does not come back with the
          routing's new callers of the policy. `Grid`, `Tree`, `Animation` and `ComboBox` pass whole in Release there.
          The other routing change (the reads outside the two controls) is not in yet: the same build is owed once it
          is.
        - [x] `Rendering` (it holds the bounded work tests of a large `Grid`), `WindowHost` and the whole `Embedded`
          program pass in Release and in Debug, and `Grid` and `Tree` pass under the sanitizer, in the conductor's
          round on `f72235280` (under slice 3, below); `Rendering`, `WindowHost` and `Embedded` pass under the
          sanitizer in the round on `8204e4d1d`.
      - [x] Slice 3, the reads outside the `Grid` and the `Tree` (`c8590f3c3`, 22 December 2026). The 17 direct reads
        of reduced motion in 14 functions of eight sources now go through the policy: a fade (the `ComboBox` list's row
        highlights, the scrollbars' hot colours, the code block's copy feedback), a movement (a `Tree` expansion asked
        through UI Automation) or a loop (the caret's blink). Where a policy was built from the flag (the scroll core
        for `ScrollPanel` and the rich text editor, the panels' layout glide), the theme's policy is passed.
        `ControlHost::SetTheme` compares the modes of the two themes' policies. The `ProgressBar`'s debug rectangle and
        the flag the `ThroughputGraph` records ask whether anything animates.
        - No behaviour change, for the same reason as above. The motion catalog prints the same line before and after.
        - The scan, test first: with the 14 entries of these functions taken out and no code change, the tooling test
          fails (23 of 26, 14 findings); after, 26 of 26. No native test was added: the scan is the test.
        - The two routing changes met in the allow list; the conductor kept the entries both leave. On the merged tip
          the scan allows 4 accesses in 4 functions, down from 60 in 43: three writes (the `ThroughputGraph`'s debug
          state, the menu slider's test seam, the default palette reading the system setting) and
          `Detail::ResolvePageTransitionMode`, which slice 4 routes. Quick checks pass there (26 of 26).
        - The worker's runs: `Animation`, `Control`, `NewControls`, `ComboBox`, `TextField`, `Accessibility`,
          `WindowHost`, `Tooltip` and `EditorControls` whole in Debug; `Animation` and `Control` in Release; the three
          `Embedded` groups before and after.
        - The fragment of the `Grid` and `Tree` routing now speaks for every control (`f72235280`): the two changes are
          one change for an application, and it sees none.
        - For the change that makes the controls follow `Reduce`: the scroll places hand the policy to the scroll core,
          which asks whether anything animates, not the class; `ControlHost::SetTheme` compares modes that are `Remove`
          for every reduced theme today, so a switch between the two forms is not seen as a change until the policy
          gives the real form.
        - [x] Not run by the worker: the sanitizer, the other suites in Release. The conductor's round on `f72235280`
          (22 December 2026): in Release the 13 suites pass (`Grid`, `Tree`, `Animation`, `ComboBox`, `Control`,
          `NewControls`, `EditorControls`, `Tooltip`, `Accessibility`, `WindowHost`, `TextField`, `Rendering` and the
          whole `Embedded` program), with no internal compiler error; in Debug the same 13 pass. Under the sanitizer
          (12 suites, without `Rendering`) 9 pass and no log holds a sanitizer report; 3 stopped at a check that
          depends on time, while two workers were building on the machine: `EditorControls` at the 300 s limit of
          `TestRichCodeBlockVisibleRangeOfTheLargestLayouts` (known, in "Checks owed across items"); `WindowHost` in
          `TestPointerPacingInputToPresentOnHardware` (up to 10 pointer dispatches for one present, presents up to 2.4
          s late); `Embedded` near its start, where a UI Automation test client did not start within its 20 s, so the
          whole `Embedded` program did NOT run under the sanitizer on that tip. The three run again under the sanitizer
          in the next round, on `8204e4d1d`.
          - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
            the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
            under the sanitizer.
      - [x] Slice 4, page changes cross-fade under `Reduce` (`683808742`, 22 December 2026; the review's corrections in
        `9b262720d`). Under `Reduce` a `PageHost` page change cross-fades the two pages in place on `curve.fade` (140
        ms, no offset, no transform, no connected flight), and a `TabControl` page change keeps its cross-fade, on
        `curve.fade`, with the arriving page painted live; under `Remove` both land at once with no picture and no
        tick. The theme's real form reaches the pages through `Detail::ThemeMotionMode`
        (`src/Controls/DxUi.MotionPolicy.h`), whose one caller is `Detail::ResolvePageTransitionMode`;
        `Detail::ThemeMotionPolicy` and the two landing rules are unchanged, so every other motion still shows under
        `Reduce` as under `Remove`. The allow list of direct reads has 3 entries left, all writes.
        - Measured by the worker's tests on the embedded host (WARP), a page of 300 by 180 DIP: at 30, 60, 144 and 240
          Hz the cross-fade asks 6, 10, 22 and 35 ticks counted from its baseline (the bound, `ceil(0.14 * rate) + 1`;
          a view that was idle takes one more first, the tick that sets its timeline's baseline), lands at 167, 150,
          146 and 142 ms, shows 0 frames with an offset or a flight, differs from `curve.fade` by 0, and holds one
          picture of 216,000 bytes, released at the landing. A `TabControl` of 400 by 120: landed at 144 ms with 16 ms
          steps, 10 frames of 35,200 pixels each (the content rectangle), one picture of 140,800 bytes, the leaving
          page painted 0 times.
        - Rules the worker chose, read by the conductor in the code: a theme that turns in mid-change lands a slide
          under `Reduce` and any change under `Remove` at the next tick, before the compositor layer hold and the
          frozen seam; a `SetPage` between a turn to `Reduce` and that tick lands a painted slide first; a cross-fade
          in flight goes on in place when reduced motion is turned off; a `TabControl` selection change in that
          interval pictures what the `curve.page` fade shows. The shared helpers gained a policy that a caller may give
          (the last parameter of `AssignAnimated`, and `AdvanceAnimatedInkUnder`), because they judge by the host's
          policy, which would land the tab's fade; the change that makes the controls follow `Reduce` may remove both.
        - [x] Seen failing first: the seven new or rewritten tests fail on the base, each at its first `Reduce` check
          (the worker's `before-*` logs, read by the conductor). On the commit they pass in Debug; the six run by name
          also pass under the sanitizer, and the three embedded ones in Release.
        - [x] The worker's runs on the commit: `Animation`, `Control`, `NewControls`, `Accessibility` and `WindowHost`
          whole in Debug, `Animation` and `Control` in Release, the Release build with 0 warnings and no compiler stop,
          the motion scan 26 of 26. The conductor's quick checks pass on `683808742` and on `9b262720d`.
        - [x] An independent review by reading (22 December 2026): no blocker. Corrected by the conductor
          (`9b262720d`): four sentences that still said every page change lands under reduced motion (the guide's
          `PageHost` and `TabControl` rows, two in the design system's overview); the specification's two paragraphs,
          which did not say that a slide that painted nothing is not landed, nor what a `TabControl` selection change
          does between the turn and the tick; the ink form of the advance, which read the host's policy at every tick
          of a control that holds a motion block (now only when a field moves); the changelog fragment, which claimed
          more than the window host tests check.
        - [x] Found by the review, not corrected: with full motion, a slide from A to B is painted, then `SetPage(C)`
          (C not painted yet), then the theme turns to `Reduce`, then `SetPage(D)` before any paint or tick. The
          landing makes C the page at rest and the cross-fade goes from C, never shown, to D: the user sees the frame
          of A and B jump to C. No choice avoids every jump there (the frame is at an offset); the specification now
          says it. Not tested.
          - [x] "Not tested" was wrong, as a worker found in the night of 23 to 24 December 2026: the third case of
            `TestPageChangeAfterATurnToReduce` already ran this sequence (C at rest after the landing, then a
            cross-fade from C to D of 140 ms). Added (`4d4e8fd8d`): A and B are destroyed at the landing, D is painted
            in place in every frame, and the final frame equals a `PageHost` set straight to D. The added clauses were
            not seen failing by themselves (the temporary fault stops at the older clause): they are guards. The
            conductor's own run on `c24e09083` is recorded with the drag after a lost left release (the tab drag
            picture, the gesture follow-ups).
        - Moved to the plan of older faults (`F17`) on 23 December 2026, by the developer's decision on older faults.
          Found by the review, older than this change and one callback wider with it: `PageHost::SetPage` decides once
          whether it animates, and the application code it runs afterwards (a detach, a focus callback, now the early
          landing) can turn the theme to `Remove`; a transition then starts, asks one tick and is landed by it. Neither
          correction worker reached it: the follow-up worker below did not start this optional point.
        - [x] Tests the review asks for (`85f62156b`, 22 December 2026; tests only, 592 lines added in the page
          transitions group and the control motion group of `Embedded`). Each case was run against a temporary change
          of the library that breaks it, and its first failing line is kept as a log: the two branches of the early
          landing and the retarget whose own page was not painted; application code inside the landing that removes the
          `PageHost` or calls `SetPage` again (at the page's detach and in its destructor); the `TabControl` selection
          change after the turn (its first frame, one `curve.fade` start, the landing 140 ms after the change);
          `PageHost` under `Reduce` in High Contrast; a disabled `PageHost`; a page over the snapshot budget for both
          controls; the passed tab of a reorder drag while a page fade holds the motion block; a frozen slide landed by
          the tick after the turn. The two clauses that could not fail are removed (the offset counts under `Reduce`).
          Rules the tests found and now state: a `PageHost` that is disabled, or given its second page before any
          paint, cross-fades normally; a `PageHost` over the budget paints both pages live in place, holds 0 bytes and
          lands at 140 ms; a `TabControl` hidden itself, disabled, not painted yet or over the budget lands at once
          with no picture.
          - The worker's runs: both groups and the suites `Animation` and `NewControls` in Debug; every new or changed
            test and the control motion group under the sanitizer. The conductor's quick checks pass on `85f62156b`.
          - Deferred to the plan of deferred tests (`T12` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December
            2026, by the developer's decision ("user visible only"). The runs it names belong to this branch's final
            proof round. Not shown able to fail: a `PageHost` given its second page before its first paint; "no tick is
            asked" for a hidden `PageHost` (it held before the correction too); the focus ring's landing while a page
            fade holds the block; the `TabControl`'s held picture in High Contrast (an older catalog check failed
            first). The follow-up worker showed the first two since. Shown since by the correction worker: the
            `PageHost` destroyed at the page's detach (a use after free under the sanitizer when the answer of
            `FinishTransition` is ignored) and the `PageHost` removed at the detach (it fails when the host and role
            checks are dropped).
          - Deferred to the plan of deferred tests (`T13` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December
            2026, by the developer's decision ("user visible only"). The runs it names belong to this branch's final
            proof round. Not done: any run in Release (the next round); a turn to `Reduce` under a compositor layer
            hold (the native composition tests cover the hold itself); no window host test was added.
        - [x] FAULT found by these tests, on `main` too, corrected on 22 December 2026 (`d99cad47e`): a use after free
          when a page's DESTRUCTOR destroys its `PageHost`. `PageHost::FinishTransition` answered "still exists" before
          its two local pages were destroyed, so a destructor that destroys the `PageHost` left the callers reading it
          (the sanitizer's report: a read in `Control::GetHost` from `PageHost::SetPage`, freed from the page's
          destructor inside `FinishTransition`). The rule now stated in the code and in the specification: a page's
          destructor is application code, as its detach is; after one ran, the `PageHost` is read only after its
          lifetime token answered. `FinishTransition` and `PageHost::ReleaseRetiredPage` destroy their pages before
          they answer (same order as before: detach the leaving page, detach the retired one, destroy the retired one,
          destroy the leaving one), and `SetPage` checks the lifetime after the two destructions of its path that does
          not animate.
          - [x] Seen failing first: six sanitizer reports (heap use after free) on the code before the correction, one
            for each place a leaving page is destroyed: the early landing, a page replaced at once, a transition landed
            at once, one landed by a tick, the retired page of a retarget, a `PageHost` hidden in mid-flight. All six
            are clean after it.
          - The worker's runs on the final code: the page transitions and control motion groups of `Embedded` under the
            sanitizer, in Debug and in Release.
        - [x] FAULT found by these tests, corrected in a first form on 22 December 2026 (`a9155247f`), which an
          independent review found incomplete (below): a `TabControl` below a hidden ancestor, or in an embedded view
          that is hidden, made and held its page picture at a selection change (140,800 bytes in the test, under
          `Reduce` and under full motion) and asked no tick. `PageHost::SetPage` had no visibility test at all: called
          while hidden (itself, an ancestor, the view), or on a native window hidden, minimised or with its
          presentation off, it kept an active transition and its leaving page until the next show, then played the
          transition. Decided by the conductor, under every form: a page change made while the control is not shown
          lands at once and holds nothing. Both controls ask one helper, `PageTransitionAccess::IsNotShown` (the
          control or an ancestor hidden, the embedded view hidden through a new private flag of the host, or the host's
          animation suspended); the landing a `PageHost` records there is on `curve.fade` under `Reduce`, as the
          `TabControl`'s.
          - [x] An older test on `main` pinned the opposite: `TestPageHostTransitionBegunWhileHiddenResumesWhenPainted`
            (suite `Animation`, from the review of October 2026) required that a page change on a hidden `PageHost`
            begin a transition, which resumed when painted. Its purpose was that the incoming page not stay transparent
            and refuse input; the new rule serves it at the root, since no transition is left to resume. The conductor
            rewrote it to the rule as `TestPageHostPageChangeWhileHiddenLandsAtOnce` (`94fae6cb8`), with the contrast
            that the same change made while shown begins a transition. The conductor's own Debug build and the suite
            `Animation` whole pass on that commit, and its quick checks pass.
          - [x] Seen failing first: in the six `PageHost` cases (itself, an ancestor, the view; full motion and
            `Reduce`) the transition stayed active and the page was held; the `TabControl` below a hidden ancestor and
            in a hidden view held 140,800 bytes under both forms; on a native window the two presentation-off rows
            failed (the hide and the minimise rows did not: see the review).
          - The worker's runs on the final code: both groups of `Embedded` in the three configurations; the unseen
            motion and animation request groups, `NewControls` and `Control` in Debug; the two native tests by name in
            Debug.
          - [x] Independent review, 22 December 2026: no blocker, no memory fault in the new code. It confirms the
            survey of the first correction (every reset or overwrite of a page in `SetPage` is followed by a lifetime
            check before the `PageHost` is read; every caller of the two functions respects the answer; the order an
            application observes is unchanged), the hidden-view flag in every path (before attach, during detach, on a
            new attach, on a native host), and that the path at once over a held transition releases the pages, the
            snapshots, their context, the flight and the pending composite.
          - [x] Found by the review, medium, corrected in a second form (`2e5298cf2`): for a native window `IsNotShown`
            read two flags that messages, a wake or a schedule change set, not the window. A window attached and never
            shown set neither, so the second `SetPage` of an application at its start began a transition and kept the
            page; a window hidden only through a parent began one at the first `SetPage` and landed the second; after
            the parent was shown again the flag was stale until a wake or a paint, so a `SetPage` on a visible window
            landed with no motion, where it played before the first correction. The host now asks the window
            (`ControlHost::IsNativeWindowNotShown`, private: the presentation or the redraw turned off, or the window
            not visible now, which counts a window never shown, hidden, hidden through an ancestor window or
            minimised). A host with no window yet counts as shown.
          - [x] Found by the review, medium, corrected (`2e5298cf2`): an embedded view of no size (how an embedding
            application usually reports a minimised window) got no tick and no paint, yet the flag stayed false. The
            host's private flag now means hidden or of no size: `EmbeddedHost::SetVisible` and `Prepare` write it and
            `Detach` clears it.
          - [x] Found by the review, medium, corrected (`2e5298cf2`): the specification, the fragment,
            `docs/controls.md` and `docs/upgrade.md` name the states that count as not shown and no longer describe a
            page change as always animated with motion on; the stale comment in `PageHost::Paint` is rewritten. The
            second review found these texts still incomplete (below).
          - [x] Found by the review, low, older than these corrections, corrected (`3514a051a`): on the path that does
            not animate, a `SetPage` made again from the leaving page's destructor left the `PageHost` holding the new
            page with no host (`SetPage` now returns when the roles changed inside that destructor: the change made
            there won); and `PageHost::Tick` read its host after a page's destructor that may have destroyed that host
            while keeping the `PageHost` (three places now return when the `PageHost` is no longer in that host). Seen
            failing first: two failed checks ("the page it brought is in the PageHost's host") and three sanitizer
            reports (heap use after free), all clean after.
          - [x] Tests the review asked for (`68ef5fab0`, tests only, with the tests of the two commits above): a native
            window never shown, hidden through its parent, minimised through its parent and with its redraw off; a page
            change over a transition already held while the parent is hidden (the pictures, their context, the flight
            and the pages that left are released: 923,236 bytes of pictures before it in the test, 0 after); a page
            change made as the parent is shown again animates; the token of the landing a `PageHost` records while not
            shown; "no tick was asked", asked again after the show; an embedded view of no size; the flag after a
            detach and a new attach; the resume of a transition's ticks in `PageHost::Paint`. Seen failing first: the
            ten runs kept from before the corrections all fail (five for the window and the view, five for the
            lifetime), and seven temporary changes of the library each make the clause they aim at fail.
          - The worker's runs on the final code: the page transitions and control motion groups of `Embedded` in the
            three configurations; the unseen motion and animation request groups in Debug; `Animation` and `WindowHost`
            whole in Release; `Animation`, `WindowHost`, `NewControls`, `Control`, `Accessibility` and `Rendering`
            whole in Debug after its first commit only.
          - [x] The conductor's integration (22 December 2026): the three commits are picked onto the fades kept under
            `Reduce` with no conflict. Its own Debug build of the tip (`68ef5fab0`) passes `Animation`, `WindowHost`,
            `NewControls` and `Control` whole and the page transitions, control motion (catalog under `Reduce`: 86
            rows, 246 runs, 0 failed), unseen motion and animation request groups of `Embedded`; its quick checks pass
            on that tip.
          - [x] Second independent review (22 December 2026, of the three commits, by reading): no blocker, no high.
            Found right: `IsNativeWindowNotShown` for a top-level window never shown, hidden or minimised, a child
            below a hidden or minimised top-level parent, the presentation off and the window's own redraw off, with no
            attached state in which a transition is then held for ever; a window visible again but still latched is
            ticked (asking for a frame releases the latch); the embedded flag at its three writes, each before any
            callback; the new early return of `SetPage`, which leaves nothing half done; the three new tests of `Tick`;
            the texts, apart from the points below.
            - [x] Medium, older than these commits, checked by the conductor in the code: on the path of `SetPage` that
              does not animate, the arriving page is attached to the host first, then application code runs in three
              places (the detach of a page held from a transition, its destructor, the current page's detach), and
              after each only the lifetime and the roles are tested, never whether the `PageHost` is still in that
              host. A leaving page that takes the `PageHost` out of its parent and destroys or changes the window
              leaves the new page installed with the old host: a use after free when the `PageHost` is attached again,
              or a page that invalidates and schedules on the wrong window. The animated path has the test. The wider
              `IsNotShown` sends applications with full motion through this path in more states. Corrected
              (`e90bd421b`, completed by `ff69134c9`): after each step that runs application code `SetPage` asks one
              question (the `PageHost` alive, its pages' roles unchanged and, for an arriving page, that page alive,
              the `PageHost` still in the host it had and the page on that host). A page the call does not install is
              refused: detached once from its host, then destroyed, as in the call's other refusals, and the `PageHost`
              stays as its own detach left it, at rest, with no transition, picture or context; this holds even when
              the `PageHost` is back in the same host before the application's code returns. `SetPage` returns nothing:
              `GetPage()` tells. A `PageHost` that leaves its host detaches the pages that only a running call holds (a
              thread-local chain of records). Seen failing first: 17 of the 18 new tests (7 as a read of freed memory
              under the sanitizer, 10 on a plain check; the 18th guards the order of detach and destruction). The
              sanitizer showed the worker two more faults on the way, corrected with it: a refused page's destructor
              read the destroyed host when the page leaving a slide was detached, and in the path that animates.
            - [x] Low, older: `PageHost::FinishTransition` with two leaving pages detaches the second through a host
              that the first one's detach may have destroyed (checked by the conductor in the code); `PageHost::Tick`
              called directly reads its host after a page's own tick; `SetPage`'s animated path and `Tick` at the
              release of a layer hold read it after an invalidation (the review could not establish that an application
              runs code there). Corrected in the same commit: `FinishTransition` holds both pages in hand while the
              first is detached; `Tick` called directly asks after each page's tick whether the `PageHost` is still in
              its host (four tests; the three host tests removed in turn each give a read of freed memory). Found not
              to need one: `Tick` at the release of a layer hold (only a native window has compositor layers, and its
              invalidation calls nothing back; a comment says so). `SetPage`'s animated path after its invalidation is
              under the shared question, with no test (the attach has already sent the single request by then; a
              callback that prepares a frame itself is the exception).
            - [x] Low, the states and the texts. A redraw block on an ANCESTOR window makes the window not visible, so
              a page change made inside it now lands at once where it played before (the pattern exists: a frame that
              blocks its redraw, changes the page, then unblocks); it agrees with the rule for the window's own redraw,
              and the texts do not name it. A host with no window yet, and an embedded view before its first `Prepare`,
              count as shown while their schedule presents nothing, so a transition begun there is held until frames
              come: only the header says it. A visible native window of no size counts as shown (its transition ends by
              time). "Minimised" is the top-level window: a minimised child window counts as shown. The specification's
              sentence on a window that becomes occluded is false for occlusion (nothing suspends the schedule there:
              the transition lands in its normal time) and its "or the page changes" is false; the `TabControl`'s
              "nothing asked" is true of the page fade only (last point below). Stated (`5091b3309`): the
              specification, the guide, the upgrade notes, the fragment and the header name the states one by one (a
              minimised top-level window; an ancestor window hidden, minimised at the top level or in a redraw block; a
              minimised child window and an occluded window are shown; a host with no window yet and an embedded view
              before its first `Prepare` are shown, and a transition begun there is held until the frames come); the
              sentence on occlusion is corrected (the ticks go on and land the transition in its normal time); the
              `TabControl`'s "nothing asked" is said of the page change alone. Not stated: a visible native window of
              no size counts as shown.
            - [x] Low, tests that cannot fail for the clause they name: "redraw off" (the message clears the visible
              style too, so the window test alone answers); `TestPageChangeAfterAReattach` (a `Prepare` rewrites the
              flag before the page change); the `TabControl`'s "no tick is asked" for a hidden view and a view of no
              size (the request always reports none there). No temporary change of the library was tried on
              `IsNativeWindowNotShown`, on the embedded flag or on the three new tests of `Tick`. The rows hide,
              minimise and presentation off already passed before the corrections: they are guards. Done (`771bf5a47`),
              with temporary changes of the library, the source restored each time, each making a test fail: each of
              the three terms of `IsNativeWindowNotShown` (the redraw term is caught by a new case alone, a show inside
              the redraw block), each of the three writes of the embedded flag, the three host tests of `Tick`, and
              `IsNotShown` in the `TabControl` (the test asked again after the show). Still not shown able to fail: the
              shared question after the invalidation of the animated path; the `TabControl`'s "no tick is asked" under
              full motion (the tab chrome asks for its own ticks, so the check after the show binds under `Reduce`
              only).
            - Decided by the conductor on the night of 23 December 2026, while the developer was away, to confirm: kept
              as built (`D6` of `MotionTestGapsFollowUp_2026-12-23.md`). Found by the review, by the specification, not
              changed: a `TabControl` below a hidden or minimised parent window lands its page change with nothing
              held, but its selected tab's own movement starts (a control under a hidden ancestor still starts its
              motion: W3.4), holds a request, and the host then looks once a second whether it is visible again,
              ticking nothing, for as long as it stays hidden (`Specs/Rendering/Rendering_Win32Host.md`). The window
              host test leaves that case out of its "asks nothing" check. Open, for every control and not for this one
              alone: whether a state change made while the window is not shown should land at once, as a page change
              now does, so that such a window sleeps whole.
          - [x] A second follow-up worker took the second review's points in four commits (`e90bd421b`, `771bf5a47`,
            `5091b3309`, `ff69134c9`, 22 December 2026): a page refused when its `PageHost` left its host inside a
            leaving page's code, with the two low lifetime points; the tests made able to fail; the texts; and the
            correction of a regression of its first commit, found by the review below. The once-a-second look was not
            in its task. Its runs on its last commit: the attach, page transitions, control motion and unseen motion
            groups in Debug, Release and under the sanitizer; `Animation` and `WindowHost` in Debug and Release on its
            third commit, not repeated after the fourth (`WindowHost` in Debug needed a second run: it stopped once at
            `TestPresentationModeComparisonOnHardware`, which passes alone and in the whole rerun). Not kept from the
            worker rules: it passed its budget (316,000 tokens), kept no notes file, and never ran the whole `Embedded`
            suite, which would have shown the regression.
          - [x] Independent review of its first commit (22 December 2026, by reading): "do not integrate as is".
            BLOCKER, new with that commit, re-read by the conductor and then SHOWN by the sanitizer on the worker's
            code (`TestPageAttachFollowsAPageHostTakenOutOfItsHost`, "a PageHost, request 2": a read of freed memory in
            `ControlHost::ForgetControl`): the arriving page was put in hand before its attach, so a `PageHost` taken
            out of its host DURING that attach detached the page through the new chain while the attach went on to put
            the page's other children on the host that was left; the attach's own correction then saw nothing to
            correct, the page was installed with children on the old host, and destroying that host left them pointing
            to it. Corrected (`ff69134c9`): the page is in hand only once its attach has returned, and the attach
            follows a `PageHost` taken out during it by itself, as before. The attach test now reads the children's
            hosts, so it fails in a plain build too (on the code before: "on its parent's host 0", then an access
            violation; it passes with the base's file).
          - [x] The conductor's own Debug build of the tip with the four commits (`0056c6ed9`, which also holds the
            follow-up on the `Slider` and the checked colours), 22 December 2026: `WindowHost`, `Control`,
            `NewControls` and `Accessibility` pass whole, `Animation` passes whole at its second run (the first stopped
            at the time limit of one catalog test on the window host, which passes alone: recorded with the `Slider`'s
            follow-up under W5.14); the page transitions, attach, control motion, unseen motion and animation request
            groups of `Embedded` pass. One conflict at the pick, in the guide's `TabControl` row (the keyboard
            reorder's sentence and this change's wording: both kept). Release and the sanitizer are owed to the round
            on the merged tip.
          - [x] The review's other points, with a third worker since 22 December 2026 (its base is the four commits;
            four commits of its own, picked onto this branch when it hands back):
            - [x] High, OLDER than these commits, while their comments and the specification say it is closed: the
              chain skips a page that is partly detached. A panel clears its own host before it visits its children, so
              when a CHILD of the leaving page takes the `PageHost` out and destroys the host (at a landing, in
              `PageHost::FinishTransition`), its next sibling is still on the destroyed host when the walk reaches it.
              The same hole in `PageHost::ReleaseRetiredPage`, whose page is not on the chain, and in the refusal's own
              detach. The tests' acting page acts after the panel's walk has finished, so none sees it. Reconciled on
              23 December 2026: reproduced and corrected (`c135035c1`), as the bullet below records.
            - [x] Medium, NEW consequence of the refusal: in a change that lands at once, a child of the current page
              that takes the `PageHost` out and puts it back before it returns leaves the page the `PageHost` keeps
              half detached (the `PageHost`'s walk attaches the page and its children again, the outer detach then goes
              on with the next sibling, and the new page is refused): that sibling's invalidations and tick requests do
              nothing until the `PageHost` changes host again. Before, the old page was replaced there. Reconciled on
              23 December 2026: corrected (`f4aeca2e8`), as the bullet below records.
            - [x] Medium, older, its consequence only suspected: `SetPage(nullptr)` asks nothing about the host, so
              after "out and back" inside the current page's detach the page is destroyed while attached to a live
              host, without the rest of its detach. Reconciled on 23 December 2026: corrected (`db2e4dec5`), as the
              bullet below records.
            - [x] Low: the `PageHost` can end with no page at all (a page never painted is replaced, its destructor
              takes the `PageHost` out, the `PageHost`'s own detach destroys the page that was leaving, the new page is
              refused), which the sentence "keeps the page its own detach left it" hides; a page class whose
              `PropagateHost` does not call the base is now refused, and only after the leaving pages were detached;
              the texts name a page's detach, destructor and tick while the code also refuses when a focus, capture,
              tooltip or invalidation callback takes the `PageHost` out (one real change: a focus or capture callback
              that takes it out and puts it back with no transition running used to end with the page installed); the
              guide does not say that a page can be refused nor that `GetPage()` tells. Reconciled on 23 December 2026:
              the texts were written by `02f797b79`: the specification and the guide name the refusals and `GetPage()`.
            - [x] Picked onto this branch on 23 December 2026 (`c135035c1`, `f4aeca2e8`, `db2e4dec5`, `02f797b79`:
              "Detach every page a running PageHost call holds, whatever part of it has already left", "Keep the page a
              PageHost shows whole when the page change is refused", "Refuse to clear a PageHost that left its host and
              came back while its page was detached", "Say when a PageHost refuses a page and what it keeps"); the four
              apply with no conflict. The conductor read the worker's eighteen logs of the new tests on its base: four
              read freed memory under the sanitizer, nine fail a check by name, five pass (guards, named as such). By
              its report: the three points above reproduced on its base under the sanitizer (a read of freed memory in
              `ControlHost::ForgetControl` reached from `PageHost::FinishTransition`; `GetFocusControl()` returning a
              destroyed control after `SetPage(nullptr)`) and corrected; a rule built that an application sees: a
              `PageHost` that changes host during ANY `SetPage` call, even if it comes back, refuses the change and
              keeps its page (a `SetPage(nullptr)` then keeps the page, where it removed it); after a refused change
              every control of the kept page is attached again to the `PageHost`'s host, so some controls see one more
              attach. Its runs: the four groups of the embedded program in Debug, in Release and under the sanitizer;
              `Animation` in Debug and Release; `NewControls` in Debug. `WindowHost` did NOT pass whole on its tip in
              either configuration: it stopped at `TestVideoMemoryMessageOrdersPresentWholeFrames` three times (passing
              alone later, three of three; never seen failing on its base). The conductor's own run on the tip with the
              four commits, in Debug, on 23 December 2026, with five workers building: `WindowHost` passes WHOLE (the
              worker never had it whole), `Animation`, `NewControls` and `Control` pass, and the embedded groups of the
              page transitions, of a parent destroyed during an attach, of the motion catalog and of the unseen motion
              end with no failure. OWED: Release and the sanitizer in the proof round.
              - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch",
                under the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in
                Release and under the sanitizer.
            - [x] An independent review by reading (23 December 2026) said "integrate with follow-up": no regression
              against the base, every path it walked is as safe as before or safer, but the texts promise more than the
              code does. Its points, the first five confirmed by the conductor in the code, with a third worker since
              23 December 2026:
              - [x] High, OLDER, and the new texts say it is covered: a host destroyed while the INCOMING page is being
                attached is read after it is freed. The joining side of `Control::PropagateHost` asks only whether the
                control still has its previous host, so it cannot see that the application destroyed the host it joins
                from that host's invalidation callback, and goes on to write to it. And a child of the incoming page
                that destroys the host at its own attach leaves the page on it: the page is held "in hand" only after
                its attach. Built on 23 December 2026 (below).
              - [x] Medium, new, the texts: the refusal is applied only between the end of the incoming page's attach
                and the installation of the page. A `PageHost` moved during the attach takes the page with it and the
                change goes on; so do a move in the destructor of the page shown on a change that lands at once (with
                `SetPage(nullptr)` the page is gone), and a move in the callbacks after installation. The guide, the
                upgrade notes, the specification and the fragment name "a page's destructor" and an "invalidation
                callback" with no such limit. The conductor's choice, to tell the developer: the behaviour stays as
                built (during its attach the page follows the `PageHost`) and the texts are corrected to say exactly
                that. Rewritten by the third worker on 23 December 2026; the second review found the new sentences
                false while a transition is running (below). Reconciled on 23 December 2026: the texts were rewritten
                (`6f9206423`, then `06e194f1d` and `4d9bb3aad`).
              - [x] Medium, a new function over an older gap: `PageHost::AttachPagesWhole` returns at once when the
                `PageHost` has no host, on a reason that is false. With a page of three children, the second child's
                detach takes the `PageHost` out and back, the nested attach reaches the first child, whose attach takes
                it out for good, and that attach walk still puts the second and third children on the host: one child
                stays on the host the `PageHost` left. The source is `Panel::PropagateHost`, which walks its children
                with the host it was given and never asks whether the panel is still on it. Built on 23 December 2026
                (below).
              - [x] Medium, the same walk: the repair's first pass can attach children to a host that a child's attach
                destroyed. Built on 23 December 2026 (below).
              - [x] Low, new, undefined behaviour: the record of a retired page is declared `const`
                (`DxUi.PageTransition.cpp`) and the chain's walker writes to it. Built on 23 December 2026 (below).
              - [x] Low, new: after the repair's second pass, children can stay on a host the `PageHost` has left; the
                specification's "every control of that page is on the host the `PageHost` ends in" names no such case.
                Built on 23 December 2026 (below): a walk stops when its container is no longer on the host it was
                walking to, and the change that moved the container has walked every child.
              - Moved to the plan of older faults (`F2`) on 23 December 2026, by the developer's decision on older
                faults. Medium, older, NOT checked by the conductor: library overrides that use the control after their
                base attach or detach ran application code, which can have destroyed it (`ColorPicker`, `MenuBar`,
                `ProgressBar`, and the sites of `ComboBox`, `TextField`, `TagPicker`, `Grid`, `Tree` and `MenuBar` that
                release a motion at the next tick in the form without a lifetime). Verified by the second review by
                reading (below); not started by the third worker.
              - [x] Possible, older, NOT checked: the last request of `PageHost::FinishTransition` runs while the
                retired page is still a member that the `PageHost`'s own detach does not reach; a callback that
                destroys the host there would leave it on that host. To settle by a test. Settled by two tests that
                read freed memory under the sanitizer on the code before, and built on 23 December 2026 (below).
              - Read by the review and found harmless in every library override: a second detach and a second attach of
                a control (an application's own override does see one more call; no text says so yet). Not tested, by
                its list: a capture, tooltip or invalidation callback that moves the `PageHost`; a move or a
                destruction during the incoming page's attach; the destructor of the page shown on a change that lands
                at once; the repair under a destroyed host or a second move; a `PageHost` with no host.
              - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch",
                under the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in
                Release and under the sanitizer.
            - [x] Built by a third worker and picked onto this branch on 23 December 2026 (`9cf318d92`, `0e5f28606`,
              `06d1e604a`, `796b1f3ca`, `6f9206423`: "Stop a host change's walk when its panel is no longer on that
              host", "Know that the host a control joins has died before touching it again", "Keep the record of a
              retired page writable", "End a transition's last request with both pages in hand", "Say exactly when a
              PageHost refuses a page"), with one line of its fragment wrapped again by the conductor (`685e55a13`);
              the five apply with no conflict. How it is built: every host change that is running is recorded on the
              owner thread's stack (the walks of `Panel`, `PageHost` and `Expander` over their children, and each
              control's own move); a walk stops when its container is no longer on the host it was walking to; the last
              change asked of a control wins; a host that is destroyed takes off itself what the running changes name.
              No report reached the conductor from that worker and its final runs did not happen: the conductor read
              its branch and its logs. In them the new tests, on the code before, read freed memory under the sanitizer
              (in `Control::PropagateHost` and in the host's tick requests) or fail a check by name, and three pass
              (guards); the embedded groups passed in Debug and under the sanitizer on its fourth commit; no suite ran
              after its base. The conductor's own run on `685e55a13` in Debug on 23 December 2026 passes: the suites
              `Animation`, `WindowHost`, `NewControls`, `Control`, `Accessibility` and `Rendering` whole, and the
              embedded groups for page transitions, a parent destroyed during an attach, the reduced-motion gates, the
              control motion catalog, unseen motion, animation requests, render effects, the panel glide, the
              `Expander` and the High Contrast colours, each with exit 0 and no failed line. Release and the sanitizer
              are owed to the proof round. OWED: Release and the sanitizer in the proof round. Not started: the
              lifetime checks in the library's other overrides.
              - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch",
                under the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in
                Release and under the sanitizer.
            - [x] A second independent review by reading (23 December 2026) said "integrate with follow-up": no
              regression in ordinary use, the failures of the logs really corrected, the records' lifetimes and nesting
              right, and the cost small (one thread-local read at each host change of a control, a push and a pop for
              each real change and each walk, no allocation, nothing per paint, tick or pointer move). Its points, the
              first two confirmed by the conductor in the code, with a fourth worker since 23 December 2026:
              - [x] Medium, NEW: destroying the host a panel has left can cancel the panel's running move to another
                host. The panel leaves host A; a child's detach shows it in another view; while it joins that view, a
                request of the view destroys A; A's end finds the panel's outer walk, sees it on no host yet and tells
                it "no host", which ends the move in progress: the panel is the other view's root with no host, a dead
                view. The same cancels a move to no host (`TakeChild` then returns a child still on its host). Before
                these commits the sequence read freed memory, so it is better, but the fragment's "ends where it was
                told last" is false there. Corrected by the fourth worker (below).
              - [x] Medium, OLDER: a `PageHost` that goes directly from one host to another keeps its retired page, and
                its snapshots, on the first: its walk moves the current and the outgoing page and ends the transition
                only when it leaves to no host. The first host, destroyed later, is read at the release of the retired
                page. Corrected in part by the fourth worker: the transition now ends at a direct change. The third
                review found the retired page still left on the first host when that host dies during the join (below).
                Reconciled on 23 December 2026: corrected (`4427c0109`), ticked under the third review.
              - [x] Medium, OLDER, seen by the worker too: `Panel::ClearChildren` holds every child out of the tree in
                a local list; if the first child's detach destroys the host, the next child's detach reads it. A
                certain read of freed memory on a public, common call (`FlexPanel`, `ScrollPanel` and `TabControl` go
                through it). Corrected by the fourth worker (below).
              - [x] Medium, NEW, the texts: "the new page follows it" is false while a transition is running (the
                `PageHost`'s own detach ends the transition and the page is then refused and destroyed), in the
                specification, the guide and the upgrade notes; "None of the pages the `PageHost` holds ... is then
                left on that host" is false for the retired page; the fragment's "This holds for every panel" and "is
                not read again" are too strong (`ClearChildren`, `ControlHost::SetRoot`), and it describes what the
                hosting guide forbids, a callback that destroys its own host: to be said as hardening, not as a
                permission. Reworded by the fourth worker, in two commits; two sentences are still false or too strong
                (the third review, below). Reconciled on 23 December 2026: the two sentences left were corrected
                (`4d9bb3aad`).
              - [x] Low, NEW: a control can end ON the host it joins without the rest of its join (the count of
                controls whose hit testing the host cannot see, the preparation marks, the measure invalidation) when
                its pending tick request runs application code that takes its container out and back. The count and the
                marks are to come first, the tick request last. Not made by the fourth worker: its test of the order
                passed on the unchanged code, in one case only. The third review reads the same gap when the host left
                dies after the arrival (below).
                - [x] Corrected by a worker and picked onto this branch on 23 December 2026 (`f63d7d41e`, "Finish a
                  control's join to its host before its tick request"): in `Control::PropagateHost` the count and the
                  marks come first, then the measure and the layout requests, and the tick request last. The fault
                  takes two nested requests: a request of the control's join takes its container out, and a request
                  made while the control leaves puts the container back; the control never left, so no second join
                  runs, and the first one was marked superseded and stopped after its tick request. Taken out and back
                  one after the other, the nested join is a whole new one and nothing is missing, which is why the
                  earlier test passed on the unchanged code. Read by the conductor in the worker's log: on the code
                  before, the new test `TestJoinIsWholeWhenThePanelIsOutAndBack` (every pair of requests; the count,
                  the layout, the content's preparation and the tick) fails by name at requests 3 and 2, with 1 control
                  counted for hit testing instead of 2, no layout and no preparation. The third review's gap (the host
                  left dies after the arrival) was closed before, by `dc96306b2`; its test still passes. An independent
                  review by reading (the same day) found nothing to correct in this commit: no step after the last one
                  that runs application code reads anything, and an ordinary join asks for the same requests (on a
                  native host only the order of the schedule change and of the repaint request changes). The
                  conductor's own run on `ad8b16632` in Debug, in the night of 23 to 24 December 2026, with four
                  workers and a proof round building: the seven quick checks pass; `NewControls`, `Animation`,
                  `EditorControls` and `Rendering` pass whole; `Control` stopped at
                  `TestButtonPreparedIconTextLayoutMatchesDrawTextW`, which is known to fail under load and passed
                  three times of three alone afterwards, so the rest of `Control` is owed to the next run; the embedded
                  groups of the host changes, of the page transitions, of reduced motion, of the control motion
                  catalog, of unseen motion, of the animation request and of the tab reorder glide end with no failed
                  line. Release and the sanitizer: at the final round.
              - [x] Low, NEW: the branch "it stays on the host it was leaving" gives back the visual preparation and
                one tick, not the caret clock nor a rich title tooltip, and no test reaches it. An override that
                swallows the re-entrant "no host" call keeps a pointer to the destroyed host, which that branch then
                reads. The caret is given back by the fourth worker and a test reaches the branch; the rich title
                tooltip is not given back (its text and its owner are erased by then); the override that swallows the
                detach is not made.
                - [x] The override that keeps the detach, corrected by a worker and picked onto this branch on 23
                  December 2026 (`b06edd2f2`, under the conductor's subject "Take a control off a destroyed host past
                  an override that keeps its detach"; the worker's own subject said the title is given back, which it
                  is not): where an override returned and its control still names the host that is being destroyed, the
                  library runs its own base step past the override, for the control it was releasing and for that
                  control's logical children (`TakeOffHost`, `TakeChildrenOffHost` in `Detail::ReleaseHostChanges`,
                  which only a host's destructor calls). Read by the conductor in the worker's logs: on the code
                  before, `TestHostGoesWithAControlsKeptDetach` and `TestHostGoesWithAPanelsKeptDetach` each end on a
                  heap-use-after-free under the sanitizer, in `ControlHost::AddScheduleRequest` reached from the branch
                  that stays. The conductor's own run on `ad8b16632` is recorded with the join's order (`W5.14`, the
                  low faults of the host change).
                - [x] The rich title tooltip is not given back, and that is now stated: its text and its owner are
                  erased once the control's own leaving has reached the host, the title stays closed when the control
                  is put back, and the pointer's next move over the titled element asks for it again; a container put
                  back before its child's own leaving has begun closes nothing.
                  `TestRichTitlePutBackAsItLeavesIsClosed` holds it; it passes on the code before (a record of the
                  behaviour, not a correction).
                - [x] An independent review by reading (23 December 2026, nothing built or run) said "integrate after
                  corrections"; it found no fault of the first rank and no change of any drawing. Its two cases where a
                  kept detach still leaves a control naming the destroyed host: a walking container that keeps the call
                  and is reached by no logical child walk (the content of a collapsed `Expander`, which reports no
                  logical child), and a keeper below a control that passed the call on. Neither is new with the commit:
                  both fail the same way without it. The specification and the fragment said more than the code does:
                  narrowed by the conductor the same night (`06ac93e8e`), with the limit of the rich title's sentence.
                  The two cases are with a worker since that night. The review's other point (library overrides that
                  read the control after their base call) is `F2` of the plan of older faults already.
                  - [x] Both cases produced under the sanitizer and corrected by a worker, with a third it found, and
                    picked in the night of 23 to 24 December 2026 (`df7304555`, "Take a kept detach off a destroyed
                    host for a walking container and below a passing one"): a walking container is itself taken past
                    its override; the release walks a panel's OWN children, not its logical ones (a collapsed
                    `Expander`'s content is no logical child), and goes on below a child that is already on no host; a
                    child that `ClearChildren` still holds and that has left is looked below. Five tests
                    (`TestHostGoesWithACollapsedContentsKeptDetach`, `TestHostGoesWithADetachKeptBelowAPassingPanel`,
                    `TestHostGoesWithADetachKeptBelowAPassingExpander`, `TestHostGoesWithAWalkingPanelTakenOut`,
                    `TestHostGoesWithADetachKeptBelowAClearedChild`): read by the conductor in the worker's logs, the
                    code before ends each on a read of freed memory in `Control::~Control`, and three temporary faults
                    each fail a named test. The specification and the fragment are widened again to what the code does.
                    The source change (38 lines) and the tests were read whole by the conductor; no second independent
                    review (a small follow-up of a reviewed change). Limits the worker states:
                    `TestHostGoesWithAWalkingPanelTakenOut` was written after the correction and was seen failing only
                    with the old line put back; a panel type that reports a logical child it does not own through
                    `Panel` is no longer reached (none in the library); the walk runs once for each running record, so
                    nested records walk the lower tree again (only while a host is destroyed with a change running).
                    The conductor's own run on `c24e09083` is recorded with the drag after a lost left release (the tab
                    drag picture, the gesture follow-ups).
                - Found by the worker, by reading, older: a control in the tree whose override keeps an ORDINARY detach
                  still names its host after that host's own end (`ControlHost::Detach` goes through the same virtual
                  call). It breaks the upgrade guide's "Pass the call to the base each time"; logged in the plan of
                  older faults (`F20` of `OlderFaultsFollowUp_2026-12-23.md`).
              - [x] Low, OLDER: `ControlHost::SetRoot` is not protected when the host is destroyed while the new root
                joins; the library overrides that read the control after their base call (the earlier review's point,
                now verified by reading: `ColorPicker`, `ProgressBar`, and the sites of `TagPicker`, `MenuBar`,
                `ComboBox`, `TextField`, `Grid` and `Tree` that release a motion at the next tick);
                `ScrollPanel::ApplyScrollMotion` reads its extent after a repaint request and before its lifetime
                check. Not made by the fourth worker. Moved to the plan of older faults (`F2` of
                `OlderFaultsFollowUp_2026-12-23.md`) on the developer's decision of 23 December 2026.
              - Suspected only: a scroller released from a host's end stops its fling against another clock (after an
                embedded host's detach). Reached by no test: the "stays" branch, the release of a walk whose container
                stands on another live host, a native window host (every test is on the embedded host), a retired page
                moved between two hosts; the second pass of `AttachPagesWhole` probably has no test left.
              - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch",
                under the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in
                Release and under the sanitizer.
            - [x] Built by a fourth worker and picked onto this branch on 23 December 2026, six commits (`2eb3bef5e`,
              `d9167e1fe`, `b4dc2c461`, `b6d789dc9`, `06e194f1d`, `2882b6738`: "Keep a control's move to another host
              when the host it left is destroyed", "Take the children a panel is clearing off a host that is destroyed
              meanwhile", "End a PageHost's transition when it goes from one host straight to another", "Give a control
              that stays on the host it was leaving its caret back", "Say what a host change survives and what it does
              not", "Name the callback that may not destroy its view"); the six apply with no conflict and change no
              public function. How: a destroyed host sends a container's walk to the host the container's running move
              is joining, else to where the container stands; a walk also records the children it holds out of the tree
              itself (one more pointer on the stack); a `PageHost` that changes host ends its transition, its leaving
              pages gone before the current page joins; the "stays" branch restarts the caret. Read by the conductor in
              the worker's logs: on the code before, two tests read freed memory under the sanitizer (`ClearChildren`)
              and five fail a check by name. The worker ran the suites on its third commit only (Debug `Animation`,
              `WindowHost`, `NewControls`, `Control`; the seven embedded groups in Debug and under the sanitizer;
              Release in part) and the seven groups on its last code; its two first commits were built with later tests
              present. The conductor's own run on `a13a58bc7` in Debug on 23 December 2026, with five workers building,
              passes: the suites `Animation`, `WindowHost`, `NewControls`, `Control`, `Accessibility` and `TextField`
              whole, and the embedded groups for page transitions, a parent destroyed during an attach, the panel
              glide, the `Expander`, the control motion catalog, unseen motion and animation requests, each with exit 0
              and no failed line. The `Tree` suite stopped in that run at a test of the motion fixture, for a fault of
              a test fixture that an earlier part of the gate introduced (recorded with the gate, corrected since); it
              is run again whole with the next picks. OWED: Release and the sanitizer in the proof round.
              - What an application can see: a move to another view, or a removal, completes when the host left first
                is destroyed; `ClearChildren` no longer reads a destroyed host and every child is told that it left; a
                `PageHost` that goes straight to another host lands its transition there; a transition the application
                starts on the new host while the old detach is still returning is no longer ended by that detach; a
                focused field put back as it leaves keeps blinking; a page attached during a running transition is
                refused (read in the code, said in the texts, no test).
              - Not made by the fourth worker, in its order: `ControlHost::SetRoot` with the host destroyed while the
                new root joins; an override that swallows the detach; the join's order (the tick last); the library's
                overrides that read the control after their base host change; `ScrollPanel::ApplyScrollMotion`, a test
                on a native window host; the second pass of `AttachPagesWhole`. Not read: the retired root of the
                active paint tree, the popups' and the menus' contents. Branches no test reaches: a held child
                destroyed by its own detach; a move whose control is gone; a leaving page that starts another
                transition or destroys the `PageHost`; the caret's second lifetime check. Of these, the ones older than
                this work (`SetRoot`, the overrides, `ScrollPanel::ApplyScrollMotion`, what was not read, a test on a
                native window host) are logged in the plan of older faults (`F2`); the others stay here.
              - The branches no test reaches and the second pass of `AttachPagesWhole` are deferred to the plan of
                deferred tests (`T14` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026, by the
                developer's decision ("user visible only"); the override that swallows the detach and the join's order
                are with a worker on this branch.
              - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch",
                under the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in
                Release and under the sanitizer.
            - [x] A third independent review by reading (23 December 2026, nothing built or run) said "integrate with
              follow-up": the walk, the held children and the transition's order hold in the ordinary cases (no child
              attached twice, none leaked or destroyed twice); no regression in an add, a removal, a clear, a page
              change or a window that closes; nothing is added to a paint, a tick or a layout pass and nothing is
              allocated; all seven new tests fail on the code before for the reason they name. Its points, not yet
              checked by the conductor in the code, with a fifth worker since 23 December 2026:
              - [x] Medium, the dangling page is OLDER and its correction incomplete: a `PageHost` that holds a retired
                page goes straight from A to B; once it has arrived on B, the join's animation request reaches the
                application, which destroys A; A's end calls the `PageHost` again for B, where nothing "leaves", so the
                transition is not ended and the retired page stays on A; the outer call then takes the retired page off
                A, which is freed. It needs B to notify twice in one join (an application that prepares inside the
                callback, which the guide forbids and the tests' own scene does). No override is needed: a panel put on
                B by its first child's detach sends a later `PageHost` child straight from A to B. To build: end the
                transition also when the outgoing or the retired page stands on another host; a test that destroys A at
                each request of B. Corrected by the fifth worker (below): the transition ends also when the outgoing or
                the retired page stands on another host; its test destroys the host left at each request of the next.
              - [x] Low, NEW: the caret can be given to a field that no longer has the focus (the application puts the
                leaving field's panel back and focuses another field in the same request; the restart then takes the
                caret from the focused field, whose caret stops blinking). `ClearChildren` reaches it. To build:
                restart only for a focused control when the caret clock has no owner. Corrected by the fifth worker
                (below): the caret restarts only for a control that has the focus, when the caret clock has no owner.
              - [x] Low, NEW: a child that `ClearChildren` holds and that is destroyed inside its own detach is read if
                the host is destroyed next (its lifetime token; it needs an owned control deleted by the application).
                To build: the walk records the leaving child's lifetime and skips an expired slot. Corrected by the
                sixth worker (below); on the code before, the sanitizer reports a read of freed memory.
              - [x] Low, OLDER: when the host left dies after the control has arrived on the next, the move is marked
                superseded and the rest of the join is skipped (the hit controls not reported, the preparations, the
                measure request). To build: an arrived move is not superseded when only the host it left died.
                Corrected by the sixth worker (below); on the code before, the new test fails at the third request.
              - [x] Low, texts: "ends its transition before a page of it joins the next host" and "None of the pages
                the `PageHost` holds… is then left on that host" are contradicted by the first point; "a control on its
                way to another host still ends there" is too strong alone (the host that dies must be neither the one
                it leaves nor the one it joins). Corrected by the sixth worker: the first is now true by the code; the
                specification has a paragraph on a destroyed host that names the three cases (neither host, the host
                left, the host joined).
              - Deferred to the plan of deferred tests (`T15` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December
                2026, by the developer's decision ("user visible only"). The runs it names belong to this branch's
                final proof round. Tests: the caret test proves nothing where the caret does not blink (it must set the
                caret settings seam) and has never run in Release; neither transition test destroys A during the join;
                not reached: the focus moved during the put-back, a `PageHost` that goes direct as a later sibling, a
                leaving page that moves the `PageHost` to a third host. Since: the caret test runs with the focus moved
                and not moved and passes in Release (the sixth worker's run); the transition test destroys the host
                left during the join. A `PageHost` that goes direct as a later sibling: the fifth worker's test of it
                failed and the sixth found the TEST at fault, not the library (it left the panel a child of a control
                taken to no host, so the panel followed it there, as the specification says; with the panel moved out
                first the scene passes at every request under the sanitizer); no test kept, the scene needing a call no
                application makes. Still not reached: a leaving page that moves the `PageHost` to a third host.
              - The conductor's choice, to tell the developer: these corrections are one condition or a few lines each,
                as the review names them; the conductor reads the fifth worker's diff itself and asks no fourth review
                for them.
              - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch",
                under the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in
                Release and under the sanitizer.
            - [x] Built by a fifth worker, which stopped half way (two of the four corrections), and a sixth, which
              finished; picked onto this branch on 23 December 2026, five commits (`4427c0109`, `c3ec5307b`,
              `fa790a08f`, `dc96306b2`, `4d9bb3aad`: "End a PageHost's transition when a page it holds stands on
              another host", "Give the caret back only to the field that still has the focus", "Skip a held child that
              its own detach destroyed", "Finish a join on the host it reached when only the host it left has died",
              "State what a destroyed host does to a control on its way"). The conductor read the five source changes
              whole (a few lines each, as the review named them) and asked no further review. The conductor's own run
              on `e4d569bbc` in Debug on 23 December 2026 passes: the suites `Animation`, `Control`, `NewControls`,
              `Accessibility`, `WindowHost`, `TextField`, `Theme` and `ComboBox` whole, and the groups of the High
              Contrast colours, the TagPicker frame, the control motion catalog, the unseen motion, the animation
              requests, the page transitions, the attach with a destroyed parent, the panel glide and the Expander of
              the embedded program, each with no failed line. OWED: Release and the sanitizer in the proof round (the
              workers ran the two groups in Release and under the sanitizer).
              - What an application can observe: a child deleted as `ClearChildren` detaches it, with the host
                destroyed in the same callback, is no longer read; a control that has reached its next host when the
                host it left is destroyed is counted for hit testing there and has its layout and preparation requested
                (this was skipped); a transition ends also when the host just left is destroyed in a direct move; a
                field put back without the focus gets no caret. No public declaration changes.
              - Seen failing first, by the workers' logs read by the conductor: the cleared child (a read of freed
                memory under the sanitizer) and the join (fails at the third request). The first two corrections' tests
                were seen failing by the fifth worker.
              - Deferred to the plan of deferred tests (`T16` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December
                2026, by the developer's decision ("user visible only"). Not covered, by reading only (the sixth
                worker): a child deleted while the release of a destroyed host takes it off, with a second host
                destroyed in the same callback. A held child deleted by the callback of ANOTHER child, which
                `ClearChildren` then reads, was so before this work: logged in the plan of older faults (`F2` of
                `OlderFaultsFollowUp_2026-12-23.md`).
              - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch",
                under the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in
                Release and under the sanitizer.
            - Left by that worker, stated: the general case in `Panel::PropagateHost` outside `PageHost` (a control
              that destroys the host while its siblings are being attached or detached; the new repair walks an attach
              and has the same exposure); a `PageHost` moved once more during the repair's second pass can still leave
              a page in part; by reading only, a direct move from one host to another in mid-transition does not carry
              the retired page along; the refusals that come from capture, tooltip and invalidation callbacks have no
              test of their own.
          - What an application observes that it did not before these commits, for a page given to `SetPage`: it is
            refused (detached, then destroyed, never shown) when the `PageHost` left its host inside a leaving page's
            detach or destructor in a change that lands at once (it was installed, pointing to the old host), also when
            the `PageHost` came back before that code returned (it was installed), and in the animated path when a
            focus, capture or tooltip callback took the `PageHost` out and back (it was installed and animated). A
            `PageHost` destroyed during the call and a nested `SetPage` that wins refused the page already; the page is
            now detached before it is destroyed there too. A `PageHost` that leaves during the page's own attach is not
            refused: the page follows it.
          - [x] Not done: the optional point above (the form read again after the early landing) was not started. A
            `TabControl` in a window never shown cannot be tested (it is not painted yet, which lands it already). "A
            window that is only occluded is shown" has no test. The worker did not run the native tests under the
            sanitizer, nor `Accessibility` and `Rendering` after its second and third commits. Release and the
            sanitizer on the merged tip: with the next round.
            - [x] "A window that is only occluded is shown" has a test since the night of 23 to 24 December 2026
              (`bcf82fc62`): `TestWindowHostPageChangesAnimateWhileOccluded`, in `WindowHost`, gives the host
              `DXGI_STATUS_OCCLUDED` at every present through the present's test seam, on a window off screen that is
              not activated; a `PageHost`'s and a `TabControl`'s page changes both animate over several frames and
              land. It proves the host's answer to an occluded present, not a window really covered on a desktop. A
              temporary fault (the window taken as not shown after an occluded present) fails it at the `PageHost`'s
              clause; the `TabControl`'s clause was not reached by it. The conductor's own run on `c24e09083` is
              recorded with the drag after a lost left release (the tab drag picture, the gesture follow-ups).
            - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch",
              under the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in
              Release and under the sanitizer. The optional point is `F17` of the plan of older faults.
        - [x] The conductor's own build and suites on the tip. Round on `8204e4d1d` (22 December 2026). Release:
          `Control`, `NewControls`, `Accessibility`, the whole `Embedded` program (with the new page change tests) and
          `MenuExitLifetime` pass; `Animation`, `WindowHost` and `Rendering` each stopped at one test
          (`TestCaretClockRestartsWhenAnAncestorShowsAgain` at its 300 s limit; a UI Automation test client that timed
          out while subscribing in `TestPointerContactsTouchAndMouseRaiseTheSameAutomationEvents`; a frame that did not
          draw and present in `TestTextRenderingWindowHostRebindsOnDpiMonitorAndSettingChanges`). The three tests pass
          when run alone from the same Release build a few minutes later. The cause is not established: two workers
          were building, and the display, whose timeout is 15 minutes, was probably off. Debug: the eight suites pass
          whole (`Animation`, `Control`, `NewControls`, `Accessibility`, `WindowHost`, `Rendering`, `Embedded`,
          `MenuExitLifetime`). Sanitizer: the same eight pass whole; `EditorControls` stopped at the 300 s limit of
          `TestRichCodeBlockVisibleRangeOfTheLargestLayouts`, so the tests after it in that suite were not reached.
          Owed: the three suites whole in Release; `EditorControls` under the sanitizer with a longer limit; every
          configuration again on the tip that holds the later corrections (the next round).
          - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
            the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
            under the sanitizer.
        - [x] The gallery tile for `Reduce` (`a414310fe`, 22 December 2026, built by a worker): "PageHost / Transition
          (Reduce)", after the full-motion tile, captured in a host of its own whose THEME selects the form (the page
          transition mode seam is not set while it runs), with a check that both pages are part faded at one place and
          nothing flies. Seen failing first under the default form ("tile starts its cross-fade"). The worker froze it
          at half the transition's time, where `curve.fade` has all but ended (the leaving page at 8%, a trace); the
          conductor moved the instant to 28% of the time, where that curve is half way, and looked at the tile at 150%
          in Light and High Contrast: both pages at one place, each half there, no offset. The worker's runs: the
          existing tile identical in five themes at 100%; `Rendering` whole in Debug and Release; under the sanitizer
          the suite stopped once at the 300 s limit of `TestGalleryTileCaptureAtOneHundredPercentMatchesTheSheet`,
          which passes alone (three workers were building: the next round runs it again). The conductor's run of the
          two gallery tests in Debug passes on the tip. The tiles after it move by one place in the sheets (the
          republished gallery will show it).
        - [x] For the normative texts of this item: the theme specification's sentence on `MotionPolicy` ("under
          reduced motion a value lands on its target at once", `Specs/UI/UI_ThemeAndTypography.md`) does not name the
          forms, and the guide does not present `reducedMotionForm` yet. Reconciled on 23 December 2026: done
          (`b8edf6863`, `fb4f6a983`): the theme specification and the guide say it.
      - [x] Slice 5 with the rest of slice 6 (the controls, the `Grid` and the `Tree` keep their colour and opacity
        fades under `Reduce`, movements land, loops rest): on the branch since 22 December 2026 in a first form
        (`0256f2b09`, `12c23a8f6`), which an independent review found incomplete (below). Slice 6 no longer waits: the
        corrections of the two rows glides are in.
        - [x] First commit (`0256f2b09`), no behaviour changed: `Detail::MotionLandsAtOnce` and
          `Detail::StateChangeLandsAtOnce` take the class of what they move, with no default, so the compiler makes
          every caller name one (42 landing rules); every direct question to the policy names a class
          (`ShouldAnimate()` stays in one place, the field the `ThroughputGraph` reports); the render effects are
          judged by what they move, whatever token the application names (a transform and a clip are movements, an
          opacity is a fade: `Detail::PolicyOfClass`, `Detail::MovedAs`); the `Slider`'s thumb size is a movement
          although on `spring.micro`. No test was changed. The worker's runs: eleven suites and four groups of
          `Embedded` in Debug, `Animation`, `Grid`, `Tree` and `ComboBox` in Release, all passing.
        - [x] Second commit (`12c23a8f6`): `Detail::ThemeMotionPolicy` reads the theme's form, so under `Reduce` a
          colour or an opacity fades on its own token, a movement lands whatever its token, and loops rest.
          `Tree::Tick` no longer returns where movements land (it would have stopped the `Tree`'s fades). The sizes
          that a hover or press wash carried land while the wash fades: the `Toggle` knob's diameter, the `RadioButton`
          dot, the `Button` text offset. The marking that kept `ThemeMotionPolicy` out of line (an internal compiler
          error at Release link time) is gone: the worker's Release build links, and so does the conductor's (below).
        - [x] The control motion catalog under `Reduce`, 86 rows in three themes (246 runs), 0 wrong: Light 65 rows
          fade, 17 land, 2 loops rest, 2 land by rule; Dark 61, 17, 2, 0; High Contrast 39, 17, 2, 22. A theme that
          turns in mid-motion, on a `Toggle`: full motion to `Reduce` lands the knob at the next tick and the wash goes
          on; `Reduce` to full motion changes nothing in flight; `Reduce` to `Remove` lands the fade at the next tick;
          `Remove` to `Reduce` starts nothing.
        - [x] Seen failing first, on the first commit: the policy a theme gives, a `Button` hover, an opacity, the
          `Toggle`, the theme turns, the catalog (161 of 246 runs) and the render effects group. The movement and loop
          clauses pass there by nature: the worker made `MotionPolicy::Allows` permit everything under `Reduce` and saw
          them fail (a transform and a clip, the wheel, the `Toggle`, the theme turns, the catalog in 63 runs, the
          `Grid` rows glide, the `Tree` reorder glide and expansion, the `Grid` pulse), then restored it.
        - [x] The conductor's own Debug build of the merged tip, 22 December 2026: `Animation`, `Control` and
          `NewControls` pass whole; the page transitions, render effects, unseen motion and animation request groups of
          `Embedded` pass; the catalog shows the same counts. The control motion group stopped at one clause of a test
          added on the branch after the worker's base ("strip: the focus ring lands at once", in the `TabControl` page
          change test): under `Reduce` the ring is a colour in place and fades. The conductor rewrote the clause to the
          rule (`0bbe37671`), with a comment of `DxUi.PageTransition.h` that the change made false; the group then
          passes. Quick checks: all 7 exit 0.
        - [x] Independent review, 22 December 2026 (read only): no blocker. It found nothing that behaves differently
          under `Remove` or under full motion but one frame (below); no geometry that still travels under `Reduce` (the
          sizes on fade tokens, the transforms, the clips, the marks, the chevrons, the glides and the scrolls land);
          no field that reports motion after it landed and no fade that goes unreported; no new read after a call into
          the application. The conductor checked each medium finding below against the code.
          - [x] Medium, corrected (`0a78d3f08`, below): the `Slider` lost its hover and press colour under `Reduce`.
            One level carries the thumb's diameter and the chrome disc's colour; named a movement for the size, it
            landed the colour too, where a `Button` beside it fades. The level now starts and advances as a fade, and
            the thumb's diameter and the touch halo's size read the level at rest; in High Contrast, where one colour
            is drawn at every level, the level is a movement and lands with no tick.
          - [x] Medium, corrected (`9d52b8c3c`, below), as the developer decided on 22 December 2026 ("Yes, fade"; it
            was built on the conductor's recommendation before the answer): the checked colours of the `Toggle` (track
            and knob), the `Checkbox` (indicator) and the `RadioButton` (circle) landed under `Reduce`, because they
            ride the field that moves the knob or the dot, on `spring.control`. A checked change made under `Reduce`
            now runs on `spring.micro`, the washes' token, and while it runs on that token the knob's place and the
            dot's size are painted at their end, whatever the theme becomes meanwhile; the marks land as before. What a
            theme turn does to a `Toggle`'s checked change in flight: from full motion to `Reduce`, the next tick lands
            the knob and its colours together (the change began as a movement); from `Reduce` to full motion the fade
            goes on with the knob at its end, a change reversed in mid-fade fades back, and the change after a landing
            travels as usual; from `Reduce` to `Remove` the next tick lands the colours; from `Remove` to `Reduce`
            nothing starts.
          - [x] Medium, corrected on 22 December 2026: a first form (`d143a5adc`), which an independent review found
            incomplete, then a follow-up (`2c941c237`, `2f70e0a38`; below): in a panel whose layout transition is on,
            an inserted child's fade and a removed child's fade landed with the glides, against the recorder's own
            header. Now under `Reduce` a child added to a `StackPanel`, `FlexPanel` or `FormPanel` fades in on
            `curve.fade` at its final place and size, the other children are at their places in the frame of the
            change, and frames are asked until the fade lands (140 ms), then none. A removed child is gone at once and
            no picture is made: the panel draws a removed child's picture BELOW the children, and the worker's pictures
            at the middle of the fade (a temporary variant that kept the picture, not committed) show 25 of 8,000
            pixels of its place that differ from the end for a middle child between opaque children, 311 of 8,000
            between text labels (the old text under the new) and 7,996 of 8,000 only for a last child, which nothing
            covers. A theme that turns to `Reduce` in mid-glide lands every place, size and picture at the next tick
            and lets the fades go on; a turn from `Reduce` to `Remove` lands the fade at the next tick; a turn back to
            full motion changes nothing in flight. The bands (the `Tree`'s expansion) are unchanged. The conductor
            reworded the commit's subject (only the added child fades), rewrapped its fragment and corrected three
            comments that the worker could not reach.
            - [x] Seen failing first: seven of the eight new tests of the panel glide group, and the recorder's new
              test, fail on the code before (the eighth, "a removal lands", is a guard). The worker's runs on the final
              code: the panel glide group in the three configurations; the expander, tree glide, grid rows glide, tree
              reorder glide, unseen motion, animation request and control motion groups and `Control`, `NewControls`
              and `Animation` in Debug. A first run counted 3 allocations in the frame test: the host's brush cache for
              a colour never drawn before, made at the new child's first paint and not by the glide; the test now adds
              a child in a colour already drawn.
            - [x] The conductor's own Debug build of the tip (`d143a5adc`), 22 December 2026: `Animation`, `Control`
              and `NewControls` pass whole, and the panel glide, expander, tree glide, grid rows glide, tree reorder
              glide, unseen motion, animation request, control motion and page transitions groups of `Embedded` pass.
            - [x] Independent review (22 December 2026, by reading): no blocker, no high. Found right: a moved item,
              with or without a velocity, is at its layout in the frame of the change (the motion core lands a
              `spring.spatial` start that the policy refuses); nothing differs under `Remove`, nor under full motion
              but for the stated exception; the `Tree`'s expansion, the `Grid` rows glide, the `Tree` reorder glide and
              the `Expander` are not reached; the fade asks its frames and stops; hit testing and UI Automation use the
              final rectangle.
            - [x] Medium, new with the fade, checked by the conductor in the code, corrected (`2c941c237`): after a
              turn from full motion to `Reduce`, a paint with no tick before it (an embedded application that sets the
              theme, then prepares a frame before it advances; a window paint that renders with no scheduled tick)
              still draws the glide in flight: children off their layout, an added child below its size, the removed
              child's picture. Before the fade, the glide stopped being drawn as soon as the theme was no longer full.
              The next tick lands it; a turn to `Remove` is still drawn at rest at once. Now, where the theme refuses
              movements, a child is drawn at its layout and size with its opacity alone and a removed child's picture
              is not drawn, from the first frame painted after the turn; the next tick or pass lands the recorder and
              releases the pictures as before. The worker found one more thing there: the panel's cached painted extent
              still held the glide's places, so the first paint after a turn, in either direction, marks it stale
              (nothing is allocated for it). Seen failing first (the new test 43 of the panel glide group): 18,792
              pixels at 96 DPI and 29,129 at 120 DPI differ from the settled look in the frame after the turn, 0 after
              the correction; the extent's bottom for a child gliding in from outside the panel was 359 where the
              settled value is 263. Under `Remove` nothing drawn changes.
            - [x] Low, new: after `Reduce` then full motion, a removed child's ghost that fades at its size shrinks in
              one frame when a later change returns the scale's base to 0.92 while it is still in flight (the test for
              fades in flight looks at the items, not at the ghosts). Found by reading, then reproduced by the
              follow-up worker in the recorder (`TestLayoutTransitionGhostKeepsItsSizeAfterReduce` fails on the code
              before: "a ghost in flight does not change its size at a later change") and corrected (`2c941c237`): the
              test for fades in flight counts the ghosts too.
            - [x] Low, texts: the exception under full motion is wider than its wording (while changes follow each
              other within 140 ms, added children stay at their size and removed ones do not shrink) and neither the
              fragment nor the specification states it; "the next tick or change lands the bands" is not true of an
              items change; the public sentence "under reduced motion every change is drawn at once" remains at
              `FormPanel` and `FlexPanel`, and one internal comment at the removed child's capture. Corrected
              (`2c941c237`): the fragment and the specification state the exception as it is (after a turn from
              `Reduce` back to full motion, for as long as each new change comes before the last fade has ended, added
              items fade in with no growth and removed ones fade out with no shrinking) and say what a tick, a change
              of items and a change of bands each land; the public comments of `FormPanel` and `FlexPanel` name the two
              forms; the comment at the removed child's capture says "movements allowed (full motion)".
            - [x] Low, tests: for four of the eight causes that land the fade (hidden, an ancestor hidden, the root
              replaced, out of its host) the panel is no longer drawn, so the test cannot see whether the fade landed;
              one expression of that test cannot be false; the UI Automation check compares the top and the height
              only; no test paints after the turn and before a tick, nor makes a second change under `Reduce` in
              mid-glide with no tick between. Done (`2f70e0a38`, and the two new tests of `2c941c237`), but for what
              the next bullet lists: the test of the landing causes reads the glide's bytes for "hidden", "an ancestor
              hidden" and "out of its host" and shows the two hidden panels again before the fade's end; its DPI
              expression is corrected (the new DPI comes with the frame, so no request is required there); the UI
              Automation check compares the left and the width too; test 43 paints after the turn and before any tick,
              test 44 makes a second change under `Reduce` with no tick between, and a recorder test makes that second
              change at a velocity. Mutants, one build, the source restored after: with the landing suppressed the
              landing test fails for the three causes; with the UI Automation rectangle narrowed and shifted the
              rectangle test fails.
            - Not checked by the review: a child drawn by a compositor layer (it would appear with no fade, as under
              full motion); the motion probe's frozen progress together with `Reduce`. A panel only scrolled out of
              view runs its fade's ticks unseen, as full motion already does.
            - [x] A follow-up worker took the review's points in two commits (`2c941c237`, `2f70e0a38`, 22 December
              2026). Its runs on its final code: the panel glide group in the three configurations; the expander, tree
              glide, unseen motion, animation request and control motion groups and `Animation`, `Control` and
              `NewControls` in Debug; the same five groups and `Animation` passed on its base. Not kept from the worker
              rules: no notes file, a format run during a test run (that run was refused and made again), build outputs
              deleted (the logs are kept).
            - [x] The conductor's own Debug build of the tip with both commits (`2f70e0a38`), 22 December 2026:
              `Animation`, `Control` and `NewControls` pass whole, and the panel glide, expander, tree glide, unseen
              motion, animation request and control motion groups of `Embedded` pass (the catalog: 86 rows in three
              themes, 246 runs, 0 failed). The conductor read both commits: the paint reads the theme at three places
              (a child's drawn visual, a removed child's picture, the extent's refresh at a turn), and under `Remove`
              the panel reads no glide at all, as before. No separate review was asked for it.
            - Deferred to the plan of deferred tests (`T17` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December
              2026, by the developer's decision ("user visible only"). The runs it names belong to this branch's final
              proof round. Left by the follow-up, low: the recorder's new check of a second change under `Reduce` at a
              velocity is not shown able to fail (the worker's mutant stopped at an older check of the same test), and
              test 44 passed before the correction, so that recorder check is the one that counts; the landing test has
              no mutant for "own size changed", "setter off", "flow direction changed" and "DPI changed", and for "the
              root replaced" only the panel's destruction can be checked; a window host's paint with no tick before it
              is not tested (it runs the same paint code as the embedded view, which is). The recorder's new tests ran
              in Debug only: Release and the sanitizer are owed to the conductor's round on the merged tip.
            - Left as it is: `Reduce` then full motion again with no tick between. The recorder never landed, so the
              old glide is drawn again until the next tick; the painted extent follows it (tested).
            - Decided by the conductor on the night of 23 December 2026, while the developer was away, to confirm: kept
              as built (`D7` of `MotionTestGapsFollowUp_2026-12-23.md`). Open, a choice of the conductor told to the
              developer: a removed child that nothing covers (the last one) could fade under `Reduce`. It needs a rule
              for "nothing covers the picture"; a true cross-fade for every removal needs the pictures drawn above the
              children.
          - [x] Medium, texts, corrected (`0a78d3f08`, `9d52b8c3c`, and `373e0a34d` for the panels' clause): the
            fragment names the `Slider`'s thumb among the fades and says that `SetOpacity` fades under each
            `PropertyMotion` but `Immediate`; the design system's sentence and the comment on
            `ThemePalette::reducedMotionForm` name the sizes that land beside a fade, the checked colours and what a
            panel's children do.
          - [x] Low, corrected as the review asked (`0a78d3f08`), which the review of that commit found worse: one
            frame differed under `Remove` (after a turn from full motion to `Remove` in mid-wash, a paint before the
            next tick drew the three sizes at their end with the colours part way). The corrections were narrowed to
            `Reduce`; now, after a turn from `Reduce` to `Remove` in mid-wash, that frame draws the sizes BACK part way
            (a hovered `Toggle`'s knob 14, part way, 14; the `Slider`'s thumb 20, part way, 20) and the tick lands
            them. Decided by the conductor: a size one frame ahead of its colour is a landing one frame early, a size
            that leaves its end is a step back; the rule becomes "wherever the policy refuses movements, a size carried
            by a wash is at its end", under `Reduce` and under `Remove`. To build (the follow-up below). Reconciled on
            23 December 2026: built (`c70f830b6`), ticked below.
          - Deferred to the plan of deferred tests (`T18` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December
            2026, by the developer's decision ("user visible only"). Low, tests, done in part (`0a78d3f08`,
            `9d52b8c3c`): the painted sizes are read (`TestWashSizesLandWhileColorsFadeUnderReduce`: the knob, the dot,
            the text offset, the thumb), the `Remove` half of the removed test is back
            (`TestButtonHoverInFlightLandsWhenTheThemeTurnsToRemove`), and the `Slider` clause of the theme turn test
            is rewritten to the rule and was seen failing. Still guards, shown able to fail only by a mutation: the
            transform, clip and wheel tests, the `Tree` block and two cases of the `Grid` rows glide.
          - Low, a suspicion the review did not confirm, the same under full motion: the `Grid`'s previous sort column
            keeps its glyph's room until the fade lands, so its title may take its room at the end of the fade. Not
            looked at further.
          - Not read by the review: the bodies of four changed test files, `ProgressBar::Tick` and
            `ThroughputGraph::Tick` line by line, High Contrast beyond the landing rules.
        - [x] The `Slider` and the checked colours (`0a78d3f08`, `9d52b8c3c`, 22 December 2026): the second correction
          worker's two commits. The second is what the developer chose ("Yes, fade", 22 December 2026). A follow-up
          worker took the review's points since (`c70f830b6`, `27c740794`, `8eae8331b`; below).
          - [x] Catalog under `Reduce` (86 rows, 246 runs, 0 failed), as fade / land / loops rest / land by rule: Light
            72 / 10 / 2 / 2 (65 / 17 before the two commits, 68 / 14 after the first); Dark 68 / 10 / 2 / 0; High
            Contrast 43 / 13 / 2 / 22 (39 / 17 before; the first commit changes nothing there, where the `Slider`'s
            level lands).
          - [x] Seen failing first (logs read by the conductor): the new tests and rows fail on the source before each
            commit (6 failed checks each time; 6 catalog runs fail before the first commit, 12 before the second), and
            each correction removed in turn makes its clause fail. The worker's runs: `Animation`, `Control`,
            `NewControls` and `Accessibility` whole and the control motion, unseen motion and animation request groups
            in Debug on the base and after each commit; `Animation`, `Control` and the three groups in Release, and the
            seven new or changed tests under the sanitizer, on the last.
          - [x] The conductor's integration (22 December 2026): the two commits are picked onto the panels' fade with
            no conflict, and the panels' clause of the three texts is replaced (`373e0a34d`). Its own Debug build of
            that tip passes `Animation`, `Control`, `NewControls` and `Accessibility` whole and the control motion
            (catalog: 0 failed of 246 runs), unseen motion, animation request, page transitions, panel glide and render
            effects groups of `Embedded`; its quick checks pass.
          - [x] Independent review of the two commits (22 December 2026, by reading): no blocker, no high. Found right:
            while the theme stays `Reduce` no size or place is painted between two states (the thumb's diameter, the
            halo, the knob's place and diameter, the dot, the text offset, the dash and the mark; a change reversed in
            mid-fade, a hover during a press fade, a touch press and its release, a control disabled or hidden in
            mid-fade, the `Slider`'s value moved by keys); hit testing, the paint overhang, the focus ring and UI
            Automation do not read the moving sizes; under full motion a checked change takes `spring.micro` only while
            a `Reduce` fade of that field is in flight, and a landed field is never misread; each fade asks its frames
            and stops, and is reported under the token it runs on; no new read after a call into the application.
            - [x] Medium, new, from the narrowing to `Reduce`: the sizes step back for one frame at a turn from
              `Reduce` to `Remove` (the point above, with the conductor's decision). Corrected (`c70f830b6`): the four
              conditions are back on "the policy refuses movements" (the text offset of `Button`, the knob of `Toggle`,
              the dot of `RadioButton`, the thumb and the touch halo of `Slider`), with the reason written once, at
              `Button::Paint`. Seen failing first (`TestThemeTurnToRemoveNeverTakesAWashSizeBackFromItsEnd`, which
              replaces the test of the frame "as it was"): at a turn from `Reduce` the knob went 14.30, 12.68, 14.30
              DIP, the dot 9.85, 8.12, 9.85, the thumb 20, 14.87, 20 and the touch halo 48, 24, 48. One more case found
              by the worker and corrected with it: a `RadioButton` hovered and checked at once lost dot size at a turn
              from full motion to `Remove` (3.76 to 3.38 DIP at 72 ms), because the size came from the look being left;
              it comes from the look the change goes to (one line, which holds at a turn from full motion to `Reduce`
              too; `TestThemeTurnToRemoveKeepsAGrowingDotAtLeastAsLarge`, seen failing on the new rule without that
              line).
            - [x] Medium, tests: none reads the touch halo's size nor any size of a `Slider` press under `Reduce` (the
              catalog reads starts, tokens, landings and ticks, never a rectangle); the scene that reads the `Slider`'s
              wash gives the accent, its hover and its pressed colour the same white, so an inner thumb whose colour
              landed would not fail. Done (`8eae8331b`): `TestSliderSizesLandWhileColorsFadeUnderReduce` reads the
              thumb, the halo and the colour levels of a hover, a mouse press, a touch press and a touch release in
              Light, Dark and High Contrast; the wash scene has three distinct accent colours and reads the inner
              thumb; the checked scene has the dash. Two mutants (the halo on the moving level with the inner thumb's
              colour landed and the checked places following the fade; the thumb on the moving level with High Contrast
              fading), the source restored after: every test run against them fails.
            - Medium, texts not touched, owed with slice 8 (in its list, below): the component pages of the design
              system and its sentence on the tokens of fades. Written by slice 8 (below).
            - [x] Low, to measure: under `Reduce` a `Checkbox` mark is at its full size from the first frame while its
              colour and the box's cross (dark on white to white on the accent in a light theme), so the mark may dim
              in mid-fade. If the contrast falls, a mark, a dot or a dash that appears is painted in its final colour
              and only what was there before fades. Measured, then corrected (`27c740794`). Before, the contrast of the
              ink's most covered pixel against the ground beside it, at 0, 35, 70, 105 and 140 ms and at the end: in
              the light theme the mark 9.59, 2.38, 1.70, 3.06, 3.70, 4.00 and the dash 8.19, 2.12, 1.58, 2.59, 3.00,
              3.19 (both dim, then come back); in the dark theme the mark 10.57, 7.80, 5.68, 5.03, 4.88, 4.80. Now a
              mark, a dash or a dot that APPEARS has its final colour from the first frame and the box's colours fade
              under it: light, the mark 1.00, 1.69, 2.85, 3.61, 3.86, 4.00, the dash 1.00, 1.55, 2.41, 2.94, 3.12,
              3.19, the dot 1.00, 1.77, 3.13, 4.01, 4.34, 4.51; dark, the mark 12.64, 8.56, 5.89, 5.07, 4.88, 4.80, the
              dot 15.06 down to 5.42. What it costs, told to the developer: in the light theme a new mark is white on
              white in its first frame and stays below 3 to 1 until between 70 and 105 ms (the dash a little longer);
              it comes with its box's colour and never dims. Ink that leaves is gone at once in every theme. The tests'
              High Contrast theme is the light palette with the flag set, so its figures are the light ones; the High
              Contrast change lands these colours. Tests: `TestAMarkThatAppearsUnderReduceNeverDims` and a stricter
              first frame in `TestCheckedColorsFadeWhileTheirMarksLandUnderReduce`, both seen failing first.
            - Low, known and kept: after a turn from `Reduce` back to full motion during a wash, the sizes go back to
              part way for the rest of that wash (the Button family did before; the `Slider` does now, its thumb from
              20 back toward 14); under `Reduce` a released touch halo is gone at once (its size is read at rest and
              the chrome disc covers its fading alpha) while a pressed one fades in; a mouse hover within the wash of a
              touch can step the thumb's colour (full motion has the same step).
            - [x] Low, tests: several clauses hold on the code before (the hover test under `Remove` whole, two blocks
              of the checked change's theme turn test: guards); a mark and a dot that leave are not read in their first
              frame; the `Checkbox` dash has no painted test under `Reduce`. Done in part (`27c740794`, `8eae8331b`):
              the first frame of a mark, a dash and a dot that leave is read, the dash has a painted test, and the
              clauses that hold before are marked as guards.
          - [x] A follow-up worker took these points in three commits (`c70f830b6`, `27c740794`, `8eae8331b`, 22
            December 2026). Its runs on its last commit: `Animation`, `Control` and `NewControls` whole and the control
            motion, unseen motion and animation request groups in Debug; `Animation` and the three groups in Release;
            its eight new, rewritten or touched tests under the sanitizer. The catalog's counts under `Reduce` are
            those of the base in Debug and Release (Light 72 / 10 / 2, Dark 68 / 10 / 0, High Contrast 43 / 13 / 22,
            with 2 loops at rest in each). On its base it ran `Control` and `NewControls` from a copy of the binaries
            (its own round had refused to go on after it started the embedded groups beside it); it kept no notes file.
          - [x] The conductor's own Debug build of the tip that holds these three commits and the page change's four
            (`0056c6ed9`), 22 December 2026: `Control`, `NewControls`, `Accessibility` and `WindowHost` pass whole;
            `Animation` passes whole at its second run (248 tests): at the first,
            `TestControlMotionCatalogOnWindowHostLight3of4` stopped at its 300 s limit before the row "Expander reveal
            with content", nothing having failed; the same binaries ran it alone fifteen times in 53 to 83 s (three at
            once, twelve an hour later, four workers building beside), and it took 54 s in the second whole run. The
            stalled run's log holds none of the lines the frame wait prints when a credit is late, so it was not one
            blocked wait; the watchdog keeps no stack. The cause is not established (each frame of that test waits on
            the swap chain's frame latency; whether the display was on at that time is not known): to watch in the
            round on the merged tip. The control motion (86 rows, 246 runs, 0 failed), unseen motion and animation
            request groups of `Embedded` pass; its quick checks pass. Release and the sanitizer are owed to the round
            on the merged tip.
          - Deferred to the plan of deferred tests (`T19` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December
            2026, by the developer's decision ("user visible only"). Left by the follow-up, low: clauses not shown able
            to fail (the two new blocks of a checked change at a turn to `Remove` hold on the base: guards; "ink that
            leaves is gone at once" had no mutant; the touch halo's size in High Contrast, where the level itself
            lands; the High Contrast ring is read as a rectangle, not from pixels; the `Slider`'s press colours are
            read as levels, only the hover's inner thumb from pixels). The first two commits had their own and
            neighbouring tests run, the whole suites ran on the last.
          - Not built, as asked: the known limit at a turn from `Reduce` back to full motion during a wash (the sizes
            go back part way for the rest of that wash). The worker's sketch, with no new state per control: start a
            wash made under `Reduce` on a second fade token with the parameters of `spring.micro`, which the paint
            would read as `CheckedFades` does; it would change the catalog's expected tokens. The High Contrast change
            comes next (the same functions).
        - [x] Two correction workers took the review's points on 22 December 2026 and both handed back: the panels'
          fades (above) and the `Slider` with the checked colours (just above). The design system's sentence, the
          fragment of the fades and the comment on `reducedMotionForm` hold the panels' clause since `373e0a34d`.
        - [x] The conductor's own Release build of the tip (`fa03b4a90`), 22 December 2026: it links with no internal
          compiler error without the marking, and `Animation`, `Grid`, `Tree`, `ComboBox`, `Control` (2 capability
          skips) and `NewControls` pass whole.
        - [x] Not done: the sanitizer on the merged tip and the other suites in Release (the next round). The worker
          ran no focus-taking suite: the menus' motion under `Reduce` is covered by the catalog alone.
          - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
            the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
            under the sanitizer.
      - [x] High Contrast ("Yes, all land", below) is taken out of that change and comes after it, as a change of its
        own: it holds under every form, full motion included. Reconciled on 23 December 2026: built and picked
        (`e6656614a`, `f428b7ee5`, `b67a93faf`).
      - [x] Slice 7, the gate: on this branch since 23 December 2026, with its review's follow-up (the fourth part,
        below). Left: two style resolutions made only for the counter, one term not shown able to fail, tests of the
        counted sites no test shows, one needless tick by a direct call.
        - [x] Slice 7, first part, built by a worker and kept on its branch (`pm2/w514-gate`, one commit, "Count the
          paints that draw content away from its place"): a frame counter `motionOffsetPaints` in
          `src/Support/WorkCounters.h`, counted once per paint of one thing drawn at a place, a size or a transform
          that is not its own because a motion is in flight (never a colour or an opacity, never what follows the
          pointer), at seventeen groups of sites: the page transition and the connected element, a panel's gliding
          child and a ghost at a scale, a render transform or a clip in motion, `Tree` and `Grid` rows and their scroll
          glide, the `Expander`'s content, a chevron between two angles, the `Button`'s text offset, the `Toggle`'s
          knob, the `Checkbox`'s dash and mark, the `RadioButton`'s dot, the `ProgressBar`'s sweep and fill, the
          `Slider`'s thumb and halo, the `ThroughputGraph`, the `TabControl`'s indicator and gliding tabs, the
          `ScrollPanel`'s glide, fling and spring back. A new test runs the motion fixture under full motion on the
          embedded host (`DxUi.EmbeddedTests.exe --test-reduced-motion`, no second word) and on a window
          (`TestReducedMotionGatesOnWindowFx11`, suite `Rendering`): every moving transition counts above 0 at 30, 60,
          144 and 240 Hz (for example the page slide 16, 30, 72 and 120 on the embedded host, the toggle 13, 26, 61 and
          101), the popup 0 at its window's last frame. Debug only; no mutant was run; the worker stopped at its budget
          (252,000 tokens). On this branch since 23 December 2026, with the third part (below).
        - [x] Slice 7, second part, built by a second worker on 23 December 2026 and kept on its branch
          (`pm2/w514-gate-2`, NOT on this branch): the first part's commit carried onto the tip with no conflict, and
          "Run the motion fixture under the Reduce and Remove forms" (tests only). The fixture now has the variants
          `reduce` and `remove` beside `default`, on the embedded host and on a window, at 30, 60, 144 and 240 Hz, with
          three gates: under `Remove` 0 ticks, 0 counted paints and 0 frames asked after the change's own; under
          `Reduce` 0 counted paints and no start of a movement or of a loop; under `Reduce` ticks only while a fade
          runs, the bound taken from the tokens' own settle times (140 ms for a page fade, 220 ms for the others), with
          one sample more on the embedded host, where a timeline started from idle runs from the next advance (the
          embedded rendering specification's rule). The committed gate is RED on the library as it is, because of the
          fault below and of nothing else; it is to be picked only together with that fault's correction. On this
          branch since 23 December 2026, with the third part (below).
          - With the worker's one-line candidate correction applied (not committed) the whole gate passes on both hosts
            in Debug, in Release and under the sanitizer, by its logs: under `Remove` 0 ticks, 0 frames asked and 0
            counted paints in all 46 phases; under `Reduce` 0 counted paints and no movement or loop started in all 46,
            and the ticks of a toggle, a checkbox or a popup equal their bound (8, 15, 33 and 54 at the four rates on
            the embedded host; 7, 14, 32 and 53 on a window). No exception had to be named: a checked change under
            `Reduce` runs on `spring.micro`, itself a fade token.
          - Read by the conductor in the worker's logs: three temporary faults each fail the gate by name on both hosts
            (a movement allowed under `Reduce`: "draws nothing away from its place"; a tick asked under `Remove`:
            "never ticks"; a fade that never lands: "ticks only while a fade runs"). NOT shown able to fail: "starts no
            movement and no loop", "ticks at most once per sample", "asks for frames only while a fade runs", the 0
            counted paints of `Remove`, and the probe's own checks.
          - The adapter printed in the logs is the software one on both hosts: no figure on hardware. Not done by that
            worker: the suites on the gate's tip (the catalog's determinism tests now also play the two variants; the
            added time is not measured), the texts, and the fixture receipts' `reducedMotion` label, which says `false`
            for both variants.
        - [x] FOUND by the gate, confirmed by the conductor in the code: a `PageHost` asks for one tick after its page
          change has landed. `PageHost::Tick` finishes the transition and still answers that it wants another tick;
          that tick finds no transition and asks for no frame. One idle tick per page change, under every form of
          motion by the code's reading; measured under `Reduce` only (the page slide: 7 ticks against a bound of 6 at
          30 Hz, 11 against 10, 23 against 22 and 36 against 35 on the embedded host; 6 against 5, 10 against 9, 22
          against 21 and 35 against 34 on a window; the progress slide, which holds two page changes, 22 against 20 and
          20 against 18). The branch that ends a transition under the theme has the same shape, and the worker's
          candidate does not cover it. With a third worker since 23 December 2026: both returns, a test of each, the
          older tests that may state the old count, then the gate green in the three configurations. Corrected on 23
          December 2026 (below), at both returns.
        - [x] To correct with it, read by the conductor in the commit: `RadioButton::Paint` resolves the control's
          style once more at every paint with the dot shown, at rest too, only to feed the counter; `Toggle::Paint`
          repeats the knob's size formula with its numbers. Both go against this plan's rule on work in a paint at
          rest; the count is to be made only while a field is in flight, with no copy of a number. Not counted and to
          look at: the menu slider's thumb, the `RichTextEditor`'s scroll glide; the highlights of `ComboBox`,
          `MenuBar`, `Toolbar`, `TagPicker` and the scroll bars were judged from names only. Not built by the second
          worker, which read the sites: no counter of style resolutions exists, so the proof is to be a temporary fault
          (the count still counts in flight and is 0 at rest); the menu slider's thumb and the `RichTextEditor`'s
          scroll glide each have one place to count; the five highlights are still not read. With the third worker.
          Built on 23 December 2026 (below): a size is counted with no second style resolution at rest, shown by two
          temporary faults that fail by name; the menu slider's thumb and the `RichTextEditor`'s scroll glide count.
          The highlights were read by the review: colour or opacity only, nothing to count.
        - [x] Slice 7, third part, built by a third worker and picked onto this branch on 23 December 2026 with the two
          first parts, five commits (`6d4a34a07`, `914b465de`, `a7b5878a5`, `0c50b901e`, `fda35df32`: "Count the paints
          that draw content away from its place", "Ask for no tick once a page change has landed", "Run the motion
          fixture under the Reduce and Remove forms", "Count a size a wash carries without resolving a style again at
          rest", "Say what the reduced forms cost on the motion fixture"); the conductor put the tick's correction
          before the fixture that needs it, so each commit passes alone; no conflict. `PageHost::Tick` now answers, at
          both of its landings, what its pages ask or the transition of a page change made in that tick, and still asks
          for the repaint. Three older tests only stated the idle tick and were brought to the new count (the
          completion tick answers "no", the cross-fade under `Reduce` takes exactly 14 ticks at 100 Hz on a window
          where it took at most 15, the fixture's progress slide is settled one step sooner); none needed the tick.
          Read by the conductor in the worker's logs: its ten new or changed tests fail by name on the code before; the
          gate ends with no failure in Debug, in Release and under the sanitizer on both hosts (under `Reduce` the page
          change ticks 6, 10, 22 and 35 times at the four rates on the embedded host and 5, 9, 21 and 34 on a window,
          its bound each time, and paints nothing away from its place; under `Remove` 0 ticks and 0 frames asked in all
          46 phases); `Animation`, `WindowHost`, `Control`, `NewControls` and `Rendering` pass whole in Debug. Every
          figure is on the software adapter. Not done by that worker: a test of the two new counting sites (the menu
          slider's thumb, the `RichTextEditor`'s glide), the three changed `Animation` tests in Release and under the
          sanitizer, the receipts' label, the added run time, a figure on a hardware adapter. The conductor's own run
          on `685e55a13` in Debug on 23 December 2026 passes: the suites `Animation`, `WindowHost`, `NewControls`,
          `Control`, `Accessibility` and `Rendering` whole, and the embedded groups for page transitions, a parent
          destroyed during an attach, the reduced-motion gates, the control motion catalog, unseen motion, animation
          requests, render effects, the panel glide, the `Expander` and the High Contrast colours, each with exit 0 and
          no failed line. Release and the sanitizer are owed to the proof round. OWED: Release and the sanitizer in the
          proof round, and the whole `Embedded` program.
          - [x] A fault of that part's fixture commit, found by the conductor's run on `a13a58bc7` on 23 December 2026
            and corrected (`66a81c1c1`, "Reduce motion in the motion fixture only for its two reduced variants"): the
            fixture's scene turned reduced motion on for every variant not named "default", so the two tests that build
            their own "scaled" variant of it (the `Tree`'s nominal text box, on a window in the `Tree` suite and on the
            embedded host in the tree data paths) saw the rows land at once and failed ("50 frames, 1 moving", where 16
            are required). The library is not concerned. Neither the worker nor the conductor had run the `Tree` suite
            or the tree data paths after that part: the conductor's lesson is to run every suite that uses a fixture
            when the fixture changes. The scene now reduces motion for its variants `reduce` and `remove` only. Proven
            by the conductor's run on `bf76490eb` in Debug on 23 December 2026: the `Tree` suite passes whole and the
            tree data paths group of the embedded program passes.
          - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
            the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
            under the sanitizer.
        - [x] An independent review by reading (23 December 2026) said "integrate with follow-up": the tick's
          correction is right on every path it read (no tick that is needed is lost; nothing of the control is read
          after the repaint request). Its points, the three first confirmed by the conductor in the code (for the
          third, the `PageIndicator` alone), with a fourth worker since 23 December 2026:
          - [x] Medium: most phases of the gate can pass while nothing happens. Every clause is an upper bound or a
            zero (the ticks are "at most" their bound); nothing checks that a phase's change happened or that its fade
            ran. To require: the ticks equal to their bound under `Reduce` (they are, in every phase read in the logs),
            a paint or a preparation at each change, the state reached at each phase's end; each shown able to fail.
            Corrected by the fourth worker: the ticks are exact, each phase states the fade it owes, and each change
            must ask for a frame, paint in its own step and reach its state (below).
          - [x] Medium, the movement OLDER: the `RichTextEditor`'s mark of a copied code block is still drawn
            progressively over 160 ms under `Reduce`, where the `Checkbox`'s mark lands: its only test asks whether
            fades are allowed. It runs on its own timer, outside the motion probe, so the gate cannot see it. With the
            follow-up it lands at once where movements are refused, inside the developer's rule for a movement with no
            picture; to tell the developer. Built by the fourth worker (below); told to the developer on 23 December
            2026.
          - [x] Medium: not counted: the `PageIndicator`'s travelling dots and ring; the `Grid`'s indeterminate marquee
            band (its spinner cells and busy header change in place: the rule is to be written); the `TabControl`'s
            indicator on its first frame and on a frame exactly over a tab. None is in the fixture, so the gate's zeros
            say nothing of them. Counted by the fourth worker, with the rule written beside the counter (below).
          - [x] Low to medium: the new term of the tick's answer (a page change made by the leaving page inside the
            landing tick) has no test in the landing under the theme, and no temporary fault removed it. Done by the
            fourth worker: the landing test also runs with the theme turned to `Reduce`, by a direct call and through
            the host, and two temporary faults that remove the term fail it.
          - [x] Low: counted while nothing is seen to move: a chevron whose spring is past its end, the
            `ThroughputGraph` before its early returns, a connected element whose two rectangles are equal, a fully
            transparent outgoing page. Style work done only for the counter while a wash is in flight: `Button::Paint`
            resolves a whole style, `RadioButton::Paint` one more, `Toggle::Paint` samples its place twice. The four
            counts are corrected by the fourth worker (below). The style work is not: the `RadioButton` and the
            `Toggle` are as they were, and the `Button` now resolves its second style at every paint of a press in
            flight under full motion (before, only for a style that offsets its text), which is what lets its first
            press frame count.
            - [x] The style work, corrected by a worker and picked onto this branch on 23 December 2026 (`ceffa825d`,
              "Resolve no style only to count a motion"). A new diagnostic counter, `frame.styleResolutions`, counts
              the `Button`, `Toggle`, `Checkbox` and `RadioButton` styles resolved from the theme. Styles resolved by
              one paint, before and after: a `Button`'s first press frame 2 and 1, its press in flight 5 and 4; a
              `RadioButton`'s first hover frame 2 and 1, its hover in flight 3 and 2, its first press frame 2 and 1,
              its press in flight 5 and 4; the `Toggle` resolved none too many and now samples its place once (by
              reading: no counter shows a sampling). The ends come from `kButtonPressedTextOffsetDip` and
              `RadioButtonDotDiameterDip`, which the theme's resolvers use too. `TestPaintResolvesNoStyleForTheCounter`
              (the reduced motion group) fails on the code before; its `Toggle` cases pass either way.
              `motionOffsetPaints` is the same in the 18 paints the worker compared. The drawing is the same: every
              enabled pressed look of the `Button`'s resolver offsets its text by the one constant on both axes
              (checked by the conductor in its five branches, and by the independent review, which also found that no
              theme, density, scale or setting of a control reaches it). The conductor's follow-up (`06ac93e8e`): the
              rest size of an unselected `RadioButton`'s dot, which the counter alone reads, is the style's default
              again, as the resolver gave it; the worker's 0 counted one more paint at the first frame of a deselection
              made while a hover or a press fades. Left as it is: under refused movements `RadioButton::Paint` resolves
              two styles for the dot's size, which the drawing uses. No test runs on a native window host: all are on
              the embedded host. The conductor's own run on `ad8b16632` is recorded with the join's order (`W5.14`, the
              low faults of the host change).
          - [x] Low, the texts: the performance specification's "the tests fail on any other figure" is false while the
            count is checked as "at most"; the fragment's "an application that counts ticks sees one fewer per animated
            page change" holds only when nothing else moves, and it does not say that the call that lands a page change
            can answer "no tick" while a frame is still to be prepared and rendered; the fixture's receipts still say
            `"reducedMotion": false` for both variants. Corrected by the fourth worker (below).
          - By a direct call of the tick only: the pages' answer is read before the landing, so a leaving page painted
            live that asked for ticks costs one needless tick. Shown to count by a test: the fixture's controls and the
            two sizes; no test shows a count for the `Button`'s offset, the `ThroughputGraph`, the `TabControl`, the
            `ScrollPanel`'s glide, the `Grid`, the `Expander`, the menu slider, the panel glide, the render effects,
            the `RichTextEditor` or the connected flight. The needless tick stays after the fourth worker, who
            corrected the comment only: removing it needs a second variable and a test with a page too large for a
            snapshot.
          - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
            the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
            under the sanitizer.
        - [x] Slice 7, fourth part, built by a fourth worker and picked onto this branch on 23 December 2026, five
          commits (`8d51fa5d4`, `16b5a47e2`, `372503b70`, `7e11506d5`, `bf76490eb`: "Make the reduced-motion gate
          exact, and unable to pass while nothing happens", "Land the copied mark of a code block at once where
          movements are refused", "Count every motion that draws away from its place, and nothing at rest", "Say
          exactly what the reduced-motion gate proves", "Wrap the reduced fades fragment at 119 columns"); they apply
          with no conflict and change no public function. The conductor read the whole change of the library's code (54
          lines: the counter's call sites, the copied mark's policy class and one comment), which is its review for
          this follow-up. The conductor's own run on `bf76490eb` in Debug on 23 December 2026 passes: the suites
          `Tree`, `Animation`, `Control`, `NewControls`, `Accessibility`, `Grid`, `EditorControls` and `Rendering`
          whole, and the groups of the tree data paths, the reduced-motion gate, the page transitions, the control
          motion catalog, the unseen motion, the animation requests, the render effects and the tab reorder glide of
          the embedded program, each with no failed line. OWED: Release and the sanitizer in the proof round (the
          worker ran there the reduced-motion group, the page transitions and the window gate; not the two new window
          tests).
          - The gate. Exact ticks alone were not enough: the bound comes from the probe's own log, so a control that
            landed at once would lower its bound to 0 and pass. Each phase now also states the fade it owes: 140 ms for
            a page change, 220 ms for the `Toggle`, the `Checkbox` and the popup, 0 for the others. Under `Reduce` the
            ticks equal their bound in all 46 phases on both hosts (753 in all on the embedded host); under `Remove`
            they are 0. Ticks at 30, 60, 144 and 240 Hz on the software adapter: a page change 5, 9, 21 and 34 on a
            window and 6, 10, 22 and 35 on the embedded host; a 220 ms fade 7, 14, 32 and 53 and 8, 15, 33 and 54; the
            progress slide at 60 Hz 18 and 20. The embedded host is one above for each fade because its timeline starts
            from idle; the test says so. To reproduce: `DxUi.EmbeddedTests.exe --test-reduced-motion`, and
            `TestReducedMotionGatesOnWindowFx11` in the `Animation` suite.
          - The receipts of every fixture now take `reducedMotion` from the host's theme after the build and carry a
            new field `motionForm` (full, reduce or remove). Added run time of the window test in Debug on a shared
            machine: 34.8 s for `Reduce` and 3.7 s for `Remove`, beside 44.8 s for the default form; the embedded
            figure was not measured (the whole group takes 16 s).
          - The copied mark. Its paint has no fade (the ink is constant and only the stroke grows), so nothing of it is
            kept under `Reduce`: the first frame after the copy shows the whole check and no tick is asked, under
            `Reduce` and `Remove`; a theme turned in mid-draw lands it at the next tick; full motion still ends at 160
            ms. What an application can see: under `Reduce` the check shows whole at once.
          - The counter. Its rule is written beside it: counted is what is drawn at a place, a size or a transform that
            is not its own because a motion is in flight; not a colour or an opacity, not what follows the pointer, not
            what is not seen; a loop's travelling band rests at its still phase; what steps through pictures in place
            (the `Grid`'s spinner and busy glyphs) is not counted. Added: the `PageIndicator`'s dots and focus ring,
            the `Grid`'s marquee band. Corrected: the `TabControl`'s indicator (compared with the selected tab), the
            chevron (by the angle it is drawn at), the `ThroughputGraph` (after its early returns, where a line, the
            bands or the marker is drawn), a connected flight (only where its rectangle is not its resting one), the
            outgoing and the incoming page (only when not fully transparent), the `ProgressBar`'s loop (not at its
            still phase). Found beyond the brief: the `Button`'s first press frame was missed (2 of 3 frames counted,
            now 3).
          - Read by the conductor in the worker's logs: on the code before, the `PageIndicator` count, the marquee band
            and the copied mark fail by name; the temporary faults of the gate (seven clauses) and of the counter
            (eight sites, and the copied mark under `Reduce`) each fail a check by name. By the worker's logs its final
            runs pass on its third commit: `Animation`, `Control`, `NewControls`, `EditorControls`, `Grid` and
            `Rendering` whole in Debug, six embedded groups in Debug, the gate in Release and under the sanitizer.
          - Deferred to the plan of deferred tests (`T20` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December
            2026, by the developer's decision ("user visible only"). Not shown able to fail: the outgoing page's
            transparency term (the test passes without it); the `PageIndicator`'s focus ring; the `ProgressBar`'s
            still-phase term; the graph's early returns and its marker; "paints in its own step" apart from "asks for a
            frame"; the receipt label.
          - Deferred to the plan of deferred tests (`T21` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December
            2026, by the developer's decision ("user visible only"). Counted with no test that shows it: the
            `ScrollPanel`, `Grid`, `Tree` and `RichTextEditor` scroll glides, the other `TabControl` glide site, the
            `Grid` row offset, the menu slider, the panel layout glide, the render effects, the `PageIndicator` ring.
            Seen only through the fixture: the `Tree` rows, the `Toggle` and the `Checkbox`, the `Slider`, the
            `ProgressBar` loop. Known gap: a chevron's first frame at angle 0 is not counted (the function does not
            know where it rests). The worker did not search the controls for motions with no call site.
          - Seen by the worker while reading, not touched and not tested: in right-to-left the `Grid`'s marquee fill is
            pinned to the right edge of its track, so its band may change width instead of travelling. Older than this
            work: logged in the plan of older faults (`F5` of `OlderFaultsFollowUp_2026-12-23.md`).
          - Rules the worker did not keep: tracked files edited while its first build ran (everything was rebuilt); its
            budget probably passed, which is why the style work was left; not every corrected counter site was seen
            failing before its correction (the temporary faults stand in).
          - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
            the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
            under the sanitizer.
        - Found by the worker: the fixture's 400 ms windows are shorter than some motions under full motion (the `Tree`
          and the `Toggle` at 30 Hz still move at their window's last step, and the tail runs into the next window),
          though the fixture's comment says a window outlasts the longest transition. The reduced forms are not
          concerned (nothing travels there); the full-motion check was written to allow for it. The two hosts' counts
          differ by one in some rows (not explained). The counter is compiled in every build, as its neighbours are.
      - [x] Slice 8, the texts: on this branch since 23 December 2026 (three commits and one of corrections, recorded
        after the list below); two places are still to correct (below). What the slice owed when it was planned (its
        review found no "reduced motion" left in the twenty files that is false under `Reduce`: those that stay concern
        movements, loops, scrolling or the caret, or name the form): the per-control sentences on reduced motion in the
        controls specification and the guide, which the `Reduce` form had made inexact (they stayed true of `Remove`):
        - the guide (`docs/controls.md`): the render effects ("land at once when the user asks for reduced motion": an
          opacity now fades), the scrolling paragraph, the `Grid` pulse and content fade ("none under reduced motion"),
          and the rows of `ProgressBar`, `TextField`, `TooltipLayer`, `Grid` and `Expander`; the upgrade notes
          (`docs/upgrade.md`), two sentences;
        - the public header (`include/DxUi/DxUi.h`), beside the motion tokens: "Under reduced motion every token lands
          at once";
        - the design system: its component pages (`Toggle`, `Checkbox`, `RadioButton`, `Slider`, `Button`: "Reduced
          motion lands every change at once and asks for no tick"), and its sentence "under the `Reduce` form fades
          keep their token", false of a checked change (from `spring.control` to `spring.micro`);
        - the theme specification: the `MotionPolicy` sentence ("resolves immediately to the target when reduced motion
          is enabled") and "Under reduced motion a retarget lands at once";
        - the controls specification: every "under reduced motion" said of a colour or an opacity fade (thirteen places
          by a line search of the worker, not read in full); those about movements, glides, scrolls and loops stay
          true.
        - [x] Built by a worker and picked onto this branch on 23 December 2026, three commits (`b8edf6863`,
          `fb4f6a983`, `e4d569bbc`: "Say what each reduced-motion form keeps and what it lands", "Say in the guide and
          the header what the Reduce form keeps", "Say in the design system what moves under the Reduce form"): texts
          and comments only, twenty files, no code. The theme specification has a section "Reduced motion" with the
          rule; the controls specification, the input specification, the guide, the upgrade notes, five comments of the
          public header, the design system's README and thirteen component pages say for each control what lands under
          `Remove` and what still fades under `Reduce`. Its third commit met the High Contrast tests' sentence on one
          line of the `ColorSwatch` page: joined by the conductor, both kept. On `e4d569bbc` the conductor's quick
          checks pass (format, docs, plan anchors, changelog) and its Debug build compiles the header with the new
          comments; texts need no other run.
          - [x] An independent review by reading (23 December 2026) read every changed sentence against the code and
            said "integrate with corrections": no sentence is wrongly narrowed to `Remove` (every such place asks the
            fade class), no condition was dropped, the five header comments are true, and the figures are right
            (`spring.micro` settles in about 220 ms from its response, damping and epsilon; `curve.fade` is 140 ms).
            False or too strong, corrected by a second worker in one commit picked onto this branch on 23 December 2026
            (`2918763a6`, "Correct what the texts say of the Reduce form"; eleven files, read whole by the conductor),
            except where a line says otherwise: Reconciled on 23 December 2026: every point of that review is ticked;
            `dbbe524cd` corrected the last.
            - [x] The `Slider`: the touch halo fades in at a press only and is gone at once at the release (the page
              says it "still fades"); the thumb has no opacity (the two specifications say "the thumb's … opacity");
              the three texts must agree.
            - [x] The animated assignment paragraph says "the token's class": a render effect is judged by what moves
              (an opacity on a spatial token still plays under `Reduce`, a transform on a fade token lands), as the
              same file and the theme specification say elsewhere.
            - [x] The new rule: an opacity that is part of a movement lands with it (the `Expander`'s reveal); a
              `TabControl` holds one picture, of the page that leaves, so "where both pictures exist" is false of it.
            - [x] The guide's `TabControl` row reads as 140 ms for the focus ring too (it is on `spring.micro`). The
              `NumericStepper` page says its field "does not move yet" and leaves the field out under `Reduce` (the
              field is a `TextField`). The `RadioButton` page's "the ring's colors" can be read as the focus ring.
            - [x] Outside the twenty files, false under `Reduce` or stale: the motion sentence and the list of controls
              of `Specs/DesignSystem/tokens.json`; the sort glyph's 140 ms on the `Grid` page and "140 ms fades" on the
              `ScrollPanel` page. The worker found, and the conductor verified in the code, that only the `Grid` and
              the `Tree` fade their scroll bar's hot colour (the one helper has those two callers): a `ScrollPanel`, a
              menu popup and the rich text editor change it at once, and the texts now say so.
            - [x] Still to correct: the `ComboBox` page's list highlight "at once … under reduced motion", false under
              `Reduce` (given to the worker of the hovered fields, which edits that line). Corrected on 23 December
              2026 with the hovered fields' follow-up (`cef2faab3`): the page names the `Remove` form.
            - [x] Left for the conductor, after the dragged tab's picture is on this branch (its worker edits those
              declarations): ONE comment of the `TabControl`'s page change in the public header (its `Lands` case) says
              "reduced motion" where the code asks the `Remove` form only; under `Reduce` the content cross-fades. The
              other comment the review named (the selection's move) is true: read by the conductor on 23 December 2026,
              it asks the movement class, which lands under both forms. Corrected by the conductor on 23 December 2026
              (`dbbe524cd`, two comment lines, done before the picture since its branch does not touch them): the
              `Lands` case names the `Remove` form, and the block says that the fade takes `curve.fade` under `Reduce`.
              The format check passes; the next build compiles it.
          - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
            the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
            under the sanitizer.
    - [x] The conductor's choices, each to put to the developer (the design's recommendation in each case): Reconciled
      on 23 December 2026: each choice is decided by the developer or was told, as its own lines say.
      - [x] Decided by the developer on 21 December 2026 ("Yes, theme field"): an application selects `Reduce`
        through a new field of `ThemePalette` beside `reducedMotion`, not a
        host setter: seven readers have a theme and no host, four of them public. Example: one line where the
        application builds its palette; the system's "show animations" still turns reduction on and off.
      - `spring.control` lands under `Reduce` (a `Toggle` knob, a `Slider` thumb): it moves across pixels, and
        the gate's "ticks only for the fade duration" stays literal. The conductor reads the decision below
        as covering it (a knob's slide is a movement with no picture); told to the developer.
      - [x] Decided by the developer on 22 December 2026 ("Yes, fade"): under `Reduce` the checked colours of a
        `Toggle`, a `Checkbox` and a `RadioButton` fade while the knob, the dot and the marks land at once. The
        question as put: do they fade (the conductor's recommendation: a colour in place fades, whatever field carries
        it), or land with the knob? Example: a `Toggle` turned on shows its knob at the right at once and its track
        going from grey to the accent colour over about a tenth of a second, as its hover wash does. It was built on
        the recommendation as a commit of its own (`9d52b8c3c`) before the answer, and stays.
      - A panel's removed child is gone at once under `Reduce`, while an added child fades in (slices 5 and 6, above):
        the panel draws the removed child's picture below the children, so those that take its place cover its fade.
        Told to the developer on 22 December 2026, with the one case that would show a fade (a last child).
      - The `Reduce` page cross-fade lasts `curve.fade`'s 140 ms, not `curve.page`'s 250 ms that the test seam
        uses today: this is the item's own text ("a `curve.fade` cross-fade"), so it is not put as a question.
      - [x] Decided by the developer on 21 December 2026 ("Yes, land at once"): a spatial motion with no picture
        lands at once under `Reduce` (a `Tree` collapse, a `Grid` row move):
        a cross-fade would need a picture of the view (691,200 bytes for a 480 x 360 view, 4.3 MB for 800 x 600
        at 150%). The item's sentence "spatial motion becomes a `curve.fade` cross-fade" therefore holds for
        the page changes, where both pictures exist; the normative text will say so.
    - [x] High Contrast: decided by the developer on 21 December 2026 ("Yes, all land"): in High Contrast every
      colour fade lands at once, so no frame shows a colour between two system colours. It is built with the
      slices that keep fades under `Reduce` (5 and 6), in the one place that decides whether a state change
      lands. Page cross-fades and the tooltip fade mix pictures, not two system colours: they are not concerned
      (told to the developer with the question).
      - [x] To build: the fades that run there today land: the `Grid` and `Tree` row hover, the `MenuBar` item,
        the buttons' hover and press, the `ComboBox` hover and open, the `TagPicker` frame, the `Splitter`,
        `NumericStepper` and `ColorSwatch` hover and press, the scrollbars' hot colour. The catalog rows run in
        the High Contrast theme then expect a landing; the design system's sentence on High Contrast and the
        controls' normative text are rewritten with it.
        - [x] A worker builds it since 22 December 2026, in four commits (the state colours land; the colours a
          movement carries are painted at their end; the catalog's rows; the texts), on the tip that holds the
          follow-up on the `Slider` and the checked colours.
          - [x] Stopped by a reboot on 22 December 2026, UNFINISHED and NOT on this branch: one commit of work in
            progress on the worker's branch `pm2/high-contrast-colors-land` (fifteen files: the state colours land,
            with the catalog's expectations they need). None of the four commits is finished. By the worker's report,
            in Debug only and not checked by the conductor: its new tests for a wash, a travel and a turn of the theme
            fail on the unchanged library; in High Contrast under `Reduce` the catalog's rows go from 43 that fade, 13
            that land, 2 loops at rest and 22 that land by rule, to 3, 17, 2 and 58; Light and Dark unchanged. Taken
            over by a second worker on 23 December 2026, which started from that commit (below).
          - [x] TO EXAMINE before anything of it is accepted: with the change, `Animation` failed in its only whole run
            (on the window host, the release of the row "NumericStepper decrease button press" gave 2 landings where 1
            was expected), and the worker then made the catalog's check for the release of a press row accept "at
            least" the expected number, saying the second landing is the hover: its guess, not verified. That is a
            weakened check; the real cause comes first. `Animation` has not been run whole since. Examined by the
            second worker on 23 December 2026 with a trace on every press row, on both hosts, in the three themes: the
            second landing is real and is the HOVER of the same button, not a fault of the change (the press lands,
            then the hover lands; no field lands twice). At a button's release the window host releases its mouse
            capture, and its handler of the capture change ends the hover of the control until the next pointer move;
            the embedded host gets no such message. The check is exact again, with the landings and the starts a
            release makes on each host; the releases of the rows that check a control are counted now. Read by the
            conductor in the catalog's code. That a control loses its hover after a click on a window is older than
            this work (below).
          - Not done: the colours a movement carries (`Toggle`, `Checkbox`, `RadioButton`, the `PageIndicator` dot),
            prepared and not applied; the texts, prepared and never run; the other suites and groups, Release and the
            sanitizer; a tooltip check and a page cross-fade check in High Contrast under full motion; the `MenuBar`
            item and the menu popup highlight, owed to a focus-taking run. A fresh worker continues from that commit.
            All since done by the second worker, except the focus-taking run.
            That run is paid since: the suite `Menu` passes whole in the three configurations in the final proof of
            this branch (24 December 2026).
          - [x] Built by the second worker and picked onto this branch on 23 December 2026 (`e6656614a`, `f428b7ee5`,
            `b67a93faf`: "Land every state color at once in High Contrast", "Paint the colors a movement carries at
            their end in High Contrast", "Say that High Contrast shows no color between two system colors"); the three
            apply with no conflict. The rule is in one place of the motion helpers. It lands: the hover, press and
            focus of the button family, of `ColorSwatch` and of `Splitter`; the focus rings of `Slider`,
            `PageIndicator`, `TabControl` and `ColorPicker`; the `ComboBox` hover, open, focus and list highlight; the
            `TextField` and `Expander` header hover and focus; the `TagPicker` frame; the `MenuBar` item and the menu
            popup highlight; the `Grid` and `Tree` row hover, selection and scroll bar hot colours. It paints at their
            end the colours that travel with the `Toggle`'s knob, the `Checkbox`'s mark and dash, the `RadioButton`'s
            dot and the `PageIndicator`'s dot. In High Contrast under `Reduce` the catalog goes from 43 rows that fade,
            13 that land, 2 loops at rest and 22 that land by rule, to 3, 17, 2 and 58 (the conductor read the after
            line in the worker's log); Light and Dark are unchanged (72, 10, 2, 2 and 68, 10, 2, 0). By the worker's
            logs its eight suites pass in Debug, four of them in Release, and its new group in the three
            configurations. The conductor's own run on the tip with the three commits, in Debug, on 23 December 2026,
            with five workers building: `Animation`, `Control`, `NewControls`, `Accessibility`, `Grid`, `Tree`,
            `ComboBox` and `Theme` pass whole; the new group of the High Contrast colours, the motion catalog (86 rows
            in three themes, 0 failed, the same 3, 17, 2 and 58 in High Contrast under `Reduce`), the unseen motion,
            the animation request and the tab reorder glide end with no failure. OWED: Release and the sanitizer in the
            proof round; the `MenuBar` item and the menu popup highlight in a focus-taking run; the gallery's High
            Contrast pictures were not compared.
            - Weaker than reported: the log of the new tests on the code before holds ONE failing check (a state wash
              under full motion), because the program stops at its first failure; the travel test and the theme turn
              test were not each seen failing. Asked of the follow-up as temporary faults. Not shown able to fail
              either: the opacity, tooltip and page cross-fade guards, the count of travels a release starts. Shown
              since by a fourth worker's temporary faults (below).
            - A choice of the worker, to tell the developer: an unselected `RadioButton`'s dot that leaves is drawn in
              the text colour while it shrinks, as the `Checkbox`'s leaving mark is; its own end colour is transparent,
              which would make it vanish at once. The review found it consistent.
            - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch",
              under the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in
              Release and under the sanitizer.
          - [x] An independent review by reading (23 December 2026) said "integrate with follow-up": the rule is stated
            once, every state colour fade it found is covered, nothing changes in Light or Dark, no repaint is lost, no
            colour can stay between its ends, and the catalog is at least as strict as before. Its points, with a third
            worker since 23 December 2026:
            - [x] Low, new: a `TagPicker` hovered through its inner box learns of it in its paint, draws the landed
              look and still asks one tick and one more identical frame, in High Contrast under full motion and under
              `Reduce`: against "a change that lands asks no tick". Corrected by the third worker (below).
            - [x] Low, new, texts: the controls specification still says the `MenuBar`'s highlight moves in High
              Contrast (it lands); the new clause "one landing per field" is too strong for the lists, which make one
              landing per change or per row; private comments of the public header, fourteen component pages of the
              design system, two comments of the `Grid` and the `Tree` and one fragment of this branch still say or
              imply that only the focus lands there. Corrected by the third worker in nineteen files (below); one page
              is still short (the `ColorSwatch` page omits the press, which lands too).
            - [x] Low, new, tests: the `TagPicker`'s inner hover in High Contrast; a turn of the theme AWAY from High
              Contrast in flight (a travel then gets its in-between colours back for the rest of the travel: cosmetic,
              to say in the text); the releases of the `Toggle`, `Checkbox` and `RadioButton` press rows; the token of
              the travel a release starts. Made by the third worker: the `TagPicker`'s inner hover. Not made: the three
              others, and the temporary faults asked above (its fourth commit, tests only, was not started). The others
              and the temporary faults are made since by a fourth worker (below).
            - [x] Low to medium, OLDER (since the first import, on `main` too), the cause verified by the review: a
              control loses its hover after a click on a window. The host releases its own capture at the button's
              release and its handler of the capture change ends the hover whatever took the capture; nothing hovers
              the control again before the next pointer move. A user sees a button stop looking hovered right after a
              click with the pointer still on it; in High Contrast it now drops in one frame instead of fading. No text
              says it is intended. The conductor's choice, to tell the developer: corrected with the follow-up as a
              commit of its own (the hover is resolved again at the pointer's place when the host's own release ends
              the capture), with the catalog's count of landings at a release brought to what is then true. Built by
              the third worker as a commit of its own ("Keep a control hovered when a click ends under a pointer that
              has not moved", on its branch `pm2/high-contrast-colors-land-3`) and HELD by the conductor: it is NOT on
              this branch. An independent review of it (below) found three medium points, and it changes the window
              host's hover for every application. Whether it is finished here or in a later plan waits for the
              developer's answer on older faults. Decided by the developer on 23 December 2026 ("Yes, follow-up plan"):
              it is finished after the merge. Moved, with its branch and its review, to the plan of older faults (`F1`
              of `OlderFaultsFollowUp_2026-12-23.md`).
            - [x] Older, outside the rule as built: some High Contrast looks AT REST are mixes (a hovered `TextField`
              or `ComboBox` mixes its border and its fill a little toward the focus and hover colours). The rule was
              decided for fades, and the follow-up words its text for changes.
              - [x] Decided by the developer on 23 December 2026 ("Yes, pure colours"): in High Contrast a hovered
                `TextField` or `ComboBox` uses only pure system colours, with no mix.
              - [x] To build as a change of its own once the follow-up is on this branch (they rewrite the same
                sentences): the two style functions of the theme get a High Contrast branch for the hovered field, each
                colour a colour of the palette whole, chosen by what the other controls already do there; Light and
                Dark unchanged to the bit; a test in the `Theme` suite; the texts. The High Contrast gallery pictures
                of the two controls change (republished at the close). Built by a worker and picked onto this branch on
                23 December 2026, three commits (`e4ecb2e20`, `a707c9101`, `c84b88e76`: "Use whole palette colors for a
                hovered field in High Contrast" (the conductor reworded the worker's subject, which said "only system
                colors": they are colours of the palette), "Say which colors a hovered field takes in High Contrast",
                "Wrap the hovered field fragment at 119 columns"). The fill stays the field's own; the border of a
                hovered, unfocused field is one whole colour from a helper; hovered and focused, it keeps the focus
                stroke; the drop button's border of a Window and of a Modern box takes the hover colour. Read by the
                conductor: the source change whole (34 lines), and in the worker's logs the two new High Contrast tests
                failing on the code before (each stops at its first mixed colour, the fill; the border mixes were not
                separately seen failing) and the Light and Dark test passing before and after. NOT as announced above:
                no gallery picture changes, no tile showing a hovered field (the worker compared 490 of 490 tiles in
                five themes before and after: identical). The conductor's own run on `e4d569bbc` in Debug on 23
                December 2026 passes: the suites `Animation`, `Control`, `NewControls`, `Accessibility`, `WindowHost`,
                `TextField`, `Theme` and `ComboBox` whole, and the groups of the High Contrast colours, the TagPicker
                frame, the control motion catalog, the unseen motion, the animation requests, the page transitions, the
                attach with a destroyed parent, the panel glide and the Expander of the embedded program, each with no
                failed line.
              - [x] Not covered by the answer, read by the conductor in the theme's code: the same file mixes colours
                in other places a High Contrast theme reaches (a disabled field's fill and border, a field's focus
                halo, the `Checkbox`'s and the `RadioButton`'s indicator borders, the tooltip's border, and the
                palette's own hover fills, which are the focus colour at an opacity). The worker lists them, changes
                none, and the list becomes a question to the developer. Listed by the worker (about thirty places, and
                the palette's own derived entries: in the gallery's black theme the field's resting fill is about
                (0.06, 0.07, 0.08), not black). All of it is on `main` too: logged as a decision in the plan of older
                faults (`F7` of `OlderFaultsFollowUp_2026-12-23.md`), with the clear and reveal buttons' hover inside a
                `TextField`, which the review below found.
              - [x] An independent review by reading (23 December 2026, nothing built or run) said "integrate with
                follow-up": the two style functions are correct, Light and Dark are unchanged for every input, no fade
                paints a colour in between, and the tests compare exactly and can fail for a wrong border, button or
                style. Its points, not verified by the conductor in the code, with a follow-up worker since 23 December
                2026:
                - [x] Medium, new: a hovered field looks like a focused one. The hover took the selection colour and
                  the focus takes the focus stroke, which the palette makes from the selection colour moved a few
                  percent; in two of the tests' palettes the two are equal. A Window or an Edit `ComboBox` draws no
                  focus accent and a `TagPicker`'s frame shows nothing but the caret (a `TextField` and a bordered
                  editor keep their accent bar). Decided by the developer on 23 December 2026 ("Yes, text colour"): a
                  hovered field takes the theme's TEXT colour whole; at rest it keeps its border and focused it keeps
                  the focus stroke. The conductor's reading: the drop button's border and the split line at hover
                  follow the same colour.
                - [x] To build: the helper returns the text colour; the tests and the sentences follow. Built and
                  picked onto this branch on 23 December 2026 (`192528b06`, "Give a hovered field the text color in
                  High Contrast, so that it differs from a focused one"): one line of the helper; before it the two
                  tests fail by name on the border, yellow where white is asked.
                - [x] Medium, inside the decision: the Window and the Modern box still fill their hovered drop button
                  with the palette's hot fill (pressed: the pressed fill), which the palette makes for hover alone by
                  moving the button fill toward the focus stroke. The conductor's choice, to tell the developer:
                  corrected here (in High Contrast the hovered and the pressed drop button keep the button fill; the
                  border shows the hover). Verified by the worker and corrected (`ebee2af83`, "Keep a hovered drop
                  button's own fill in High Contrast"): hovered, with its list open or not, the Window and the Modern
                  box keep the button fill; before it the test fails by name on the button fill. The Modern box's fill
                  was not seen failing on its own (the Window rows stop the test first).
                - [x] Low, newly visible: the Window box draws its split line over the drop button's left stroke in the
                  resting colour, so a dim line sits between two bright ends at hover. To build: the split line takes
                  the hover colour at hover in High Contrast. Corrected in the same commit, and for the Edit box too,
                  which had the same fault (one test fails by name for each before it).
                - [x] Texts false or too strong: "mixes no colour there" (false over the field's clear or reveal
                  button); the fields built on them (an editor drawn without a border now shows NO hover in High
                  Contrast: its only cue was the fill's tint; the same for a focused `TextField`); the border sentences
                  of the theme specification, of the `TextField` page and of the fragment (false when the field is
                  focused; the Modern box has no drawn border); "the field as TextField" on the `ComboBox` page (false
                  for the Modern box); "no longer shows mixed colours" (too strong: the palette's own entries are
                  derived). Each verified by the worker in the code and corrected (`cef2faab3`, "Say exactly which
                  colours a hovered field takes in High Contrast": the two specifications, the `TextField` and the
                  `ComboBox` pages, the fragment).
                - [x] Tests: every case passes the same value for the focus and for the keyboard focus; no case
                  compares a hovered field with a focused one; not covered: disabled and hovered, the list open and not
                  hovered, the resting colours, any painted pixel. Added (`29820308f`, the test
                  `TestHighContrastHoveredFieldAgainstFocusedOne`): a hovered field against a focused one for the
                  `TextField` and the three boxes, the focus from the pointer, a disabled field under the pointer, a
                  list open with the pointer away. Only the hovered-against-focused clause stopped the run on the code
                  before; the three others record what the code does. STILL OPEN: no painted pixel is checked (a
                  hovered `TextField` and a hovered Window box on the embedded host at 100 and 150%).
                  - [x] The painted pixel, added by a worker and picked in the night of 23 to 24 December 2026
                    (`3c301fc61`): `TestFieldBordersArePainted`, in the High Contrast colours group, reads one pixel of
                    the top edge and one of the left edge of a `TextField` and of a Window `ComboBox`, at rest, hovered
                    and focused, at 100 and 150%, against the theme's colour. Under a temporary fault (a hovered
                    `TextField` painted with its resting border) it fails by name; the `ComboBox` half was given no
                    fault of its own. The conductor's own run on `c24e09083` is recorded with the drag after a lost
                    left release (the tab drag picture, the gesture follow-ups).
                - Low, recorded only: with a palette filled by hand (a black window, the input border and the text
                  white) the hover can equal the look at rest. A disabled Modern box under the pointer shows its hover
                  backplate in every theme: older, logged in the plan of older faults (`F8`).
                - [x] The follow-up, a worker's four commits picked onto this branch on 23 December 2026 (`ebee2af83`,
                  `192528b06`, `29820308f`, `cef2faab3`), seven files; its source change is twenty lines of the two
                  style functions, read whole by the conductor (a small follow-up of a reviewed change: no second
                  review). The conductor's own run on `cef2faab3` in Debug on 23 December 2026 passes: the quick checks
                  (format, docs, plan anchors, motion, changelog), the suites `Theme`, `TextField` and `ComboBox`
                  whole, and the groups of the High Contrast colours and of the control motion catalog of the embedded
                  program, each with no failed line. What it leaves, each to tell the developer:
                  - [x] A LIMIT of the decision, found by the worker and verified by the conductor in the code: the
                    palette draws the focus stroke in the selection colour only where that colour reads on the window
                    (4.5 to 1); else it takes the accent, and where the accent does not read either, the TEXT colour.
                    In such a theme a hovered field and a focused one have the same border again: a `TextField` still
                    differs by its accent bar, a Window box by its drop button's border, an Edit box and a
                    `TagPicker`'s frame by nothing but the caret. The test says so palette by palette (equal exactly
                    there, different everywhere else). The four contrast themes that ship with Windows are not such
                    themes (read by the conductor from their files on this machine: the selection reads on the window
                    at 6.8 to 11.8 to 1); a theme a user makes can be. Decided by the developer on 23 December 2026
                    ("Yes, accept it"): in such a theme hover and focus may look alike; the specification says it and
                    the test records it; nothing more is built.
                  - The worker's choice: a box that is focused AND hovered keeps the focus stroke on its field, and its
                    drop button's border (with the Window box's split line) takes the text colour.
                  - As before the follow-up: a focused `TextField` and an editor drawn without a border show no hover
                    in High Contrast; the clear and the reveal button inside a `TextField` still hover with a
                    translucent fill (`F7` of the plan of older faults).
                  - Read by the conductor in the code: a box whose list is OPEN with the pointer away keeps the
                    palette's pressed fill for its drop button in High Contrast, a mix of the button fill and the focus
                    stroke (older; the palette's derived entries are `F7` of the plan of older faults). So the pointer
                    coming onto an open box now changes the drop button's fill to its own, with the text colour on its
                    border.
                  - Seen and not changed, older: a DISABLED Window box under the pointer takes the palette's hot fill
                    for its drop button in every theme, High Contrast included (the new test records it); whether a
                    host ever marks a disabled box as hovered is not checked. Added to `F8` of the plan of older
                    faults.
                  - [x] Missed by the conductor's proof of that follow-up, which ran `Theme`, `TextField` and
                    `ComboBox` only, and found by its run of `Animation` on the lifted tab picture: with the text
                    colour at hover, the `TagPicker` field border's pair of the colour pairs test, in that test's black
                    High Contrast theme, measures within the margin (0.0005) of the threshold (0.02) between the two
                    colour spaces, where the test's own reference and the library could disagree on the side; the test
                    refused any such pair ("no pair sits on the threshold"). Corrected by the conductor in the test
                    alone (`107931646`, "Let a color pair on the perceptual threshold take the side the core
                    measures"): such a pair takes the side the library measures, is marked in the printed list and
                    counted, and fewer than one pair in fifty may be so. A check was relaxed, and the developer is
                    told: the old one was a statement about the test's colours, not about the library, and no colour
                    fade runs in High Contrast. After it the whole `Animation` suite passes in Debug on `107931646`:
                    that pair is printed as on the threshold (0.0195), the only one of 200. From now on a change of
                    theme colours is proven with `Animation` too.
                  - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this
                    branch", under the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole
                    in Debug, in Release and under the sanitizer.
          - [x] Built by the third worker and picked onto this branch on 23 December 2026, two of its three commits
            (`cbe1d5315`, `f96ba0973`: "Land a TagPicker's inner hover in High Contrast without asking a tick", "Say
            exactly what lands in High Contrast"); they apply with no conflict without the held one. The `TagPicker`'s
            inner box now tells the picker of its hover last in its own hover change (an internal access, one private
            friend line in the header); a change that lands is recorded as the picker's own hover is, and the paint
            still writes no state. The same correction removes the same extra tick and the same redundant repaint
            (22,820 pixels in the worker's log) under `Remove`. From a tag to the box the frame's hover lands off, then
            on: two landings, one frame, no tick. The texts say the rule for changes ("The rule is about changes, not
            about looks at rest") and call no look at rest a known limit. Read by the conductor in the worker's logs:
            the new `TagPicker` test fails on the code before. The conductor's own run on `a13a58bc7` in Debug on 23
            December 2026, with five workers building, passes: the suites `Control`, `Accessibility`, `Animation`,
            `NewControls`, `ComboBox`, `Theme`, `Tooltip` and `TextField` whole, and the embedded groups of the High
            Contrast colours, the `TagPicker` frame (all of it), the control motion catalog, unseen motion and
            animation requests, each with exit 0 and no failed line. OWED: Release and the sanitizer in the proof
            round.
            - The new `TagPicker` test checks the first frame, the ticks and the starts, not the count of landings (the
              review). A sentence of the new texts rests on reading only: a theme turn away from High Contrast in
              mid-travel gives the travel its in-between colours back.
            - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch",
              under the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in
              Release and under the sanitizer.
          - [x] The hover kept after a click, HELD (see above). An independent review by reading (23 December 2026,
            nothing built or run) said "integrate with follow-up": the flag that marks the host's own capture release
            cannot go stale, no real input state is read (the last message's state is used), the host, the window and
            the controls are tested again after each call that can run the application, and the motion catalog is not
            weaker (a release expects exactly its landings on both hosts). Its points, none checked by the conductor in
            the code yet: Moved with these points to the plan of older faults (`F1`), which carries their boxes.
            - Medium, new: a hover change that the leaving control's own callback interrupts counts as done. Press on
              A, release over B; A's hover callback changes a visibility, bounds or the tree; the hover update returns
              early with A still recorded as hovered, and the handler skips its cleanup: A gets no mouse-leave, B is
              not hovered, and the next move tells A that its hover ended a second time. Before, the hover ended
              completely.
            - Medium, new effect, read and not reproduced: a touch tap that reaches the host as promoted mouse messages
              (an application whose window procedure does not forward the pointer messages) can leave the control
              hovered after the finger lifts. Contacts the host routes itself are safe.
            - Medium, new, a test: the test of a capture taken by another window keeps the button down in its three
              cases, so the conditions "the host's own release" and "no other window" could be dropped and it would
              still pass.
            - Low, new on a window: the `Tree`'s hovered row stays where a reorder drag began, away from the pointer,
              until a move (the leave at the release used to clear it); the same for the `Grid`'s hovered column after
              a header reorder or a column resize. A `TabControl` close button: the release no longer clears the
              hovered tab and a removal does not adjust it, so the tab that takes the index looks hovered. A `Button`
              that its click moves stays hovered away from the pointer; one whose click opens a drop-down or a modal
              dialog keeps its hover until Windows reports the leave. Suspected: a release over a child window that
              covers the client area.
            - Low, texts of the held commit: the hover ends "on `WM_CANCELMODE`" is false without a capture; "when a
              touch or pen contact lifts" is false for the promoted tap; the fragment's "hovered at once, without
              waiting for a move" is false for a `ScrollPanel`'s child, a row or a tab, and "stays hovered while the
              pointer is still on it" is too strong.
            - In the worker's log on the code before, the line of a third failing test ("a pressed finger hovers its
              control") comes from a check that the final test no longer holds: no log shows the added touch check
              passing before the change. Two of the new tests are guards (they pass on the code before).
          - [x] Tests added by a fourth worker and picked onto this branch on 23 December 2026, three commits
            (`d7a460bd7`, `224d475ae`, `12b7657f1`: "Show that the High Contrast colour tests can fail", "Test a theme
            turn away from High Contrast, the check rows' releases and what a release starts", "Say that a
            ColorSwatch's press lands in High Contrast too"); tests only and one sentence of one design system page,
            the library unchanged, and no fault of the library found. Added: the count of landings of each move of the
            `TagPicker`'s inner hover (one, and two between a tag and the box in either direction: off, then on); a
            turn of the theme AWAY from High Contrast while a `Toggle`, a `Checkbox`, a `RadioButton` and a
            `PageIndicator` travel (colours at their end before the turn; after it every frame equals in pixels the
            same travel run in Light throughout; no start at the turn and no tick after the landing: the code does what
            the specification says); the releases of the three press rows that check a control (the travel a release
            starts, its token, one landing); the count and the token of what each change of a travel starts. The
            conductor's own run on `e4d569bbc` in Debug on 23 December 2026 passes: the suites `Animation`, `Control`,
            `NewControls`, `Accessibility`, `WindowHost`, `TextField`, `Theme` and `ComboBox` whole, and the groups of
            the High Contrast colours, the TagPicker frame, the control motion catalog, the unseen motion, the
            animation requests, the page transitions, the attach with a destroyed parent, the panel glide and the
            Expander of the embedded program, each with no failed line. OWED: Release and the sanitizer in the proof
            round (the worker ran the two groups there).
            - Temporary faults, read by the conductor in the worker's logs (one failing line each, the group stops at
              its first): a travel that paints its in-between colour again, a turn to High Contrast that does not land
              the colours in flight, an opacity that lands at once, a tooltip that does not fade, a page change that
              does not fade, one landing too many at the inner hover, a painted colour that stays at rest after High
              Contrast: each fails the group by name. For the first, the failing line is the new release check; the
              travel test alone is not shown.
            - Deferred to the plan of deferred tests (`T22` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December
              2026, by the developer's decision ("user visible only"). Not shown able to fail: the new test that a wash
              that lands still paints at the next frame (a fault that skips the declaration is not caught: the pointer
              handling repaints the control anyway; it is a guard). Skipped: the comparison of UI Automation events at
              a landing between Light and High Contrast (the embedded program has no client that listens, and events
              are raised only for one).
            - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch",
              under the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in
              Release and under the sanitizer.
        - The conductor's choices inside the developer's rule, told to the developer on 22 December 2026 (each can be
          changed):
          - A state wash lands whole: a hover, press, focus, selection, highlight or hot colour change lands at once,
            WITH the small sizes its field carries (the `Toggle`'s knob diameter, the `RadioButton`'s dot, a pressed
            `Button`'s text offset). A size may land with its colour; a colour between two system colours may not show.
          - A travel still moves under full motion, with its colours at their end: a field that carries a place (the
            `Toggle`'s knob, a chevron's turn, a mark being drawn, an indicator's, a tab's, a row's or a panel's glide,
            a page's slide, scrolling) follows the form of motion as today, and every colour it also carries is painted
            at its end from the first frame. A `Toggle` turned on under full motion shows its knob sliding over a track
            already in its final colour.
          - Pictures are not concerned: a page or connected element cross-fade, the tooltip's fade, a child added to a
            panel, an opacity set with `SetOpacity`, a drag picture mix a whole picture with what is under it, as a
            window that appears does. The question that classes a fade: is one shape drawn in a colour between its two
            state colours? The worker lists every classing.
          - The `Slider`'s level is unchanged there (a size and no colour); rainbow mode's own terms stay; under
            `Reduce` in High Contrast the colour fades that `Reduce` keeps elsewhere land, and pictures still fade.
          - No public addition: `MotionPolicy::Allows(MotionClass::Fade)` stays true in High Contrast, because pictures
            still fade there; the rule sits beside `Detail::StateChangeLandsAtOnce`, in one place, and every existing
            High Contrast term of a control is folded into it.
          - Owed to the conductor's focus-taking run: the `MenuBar` item and the menus in High Contrast (the worker
            cannot run the `Menu` suite).
            Paid since: the suite `Menu` passes whole in the three configurations in the final proof of this branch (24
            December 2026).
    - What was put to the developer: High Contrast, laid out; nothing of it changed in this item until the
      choice. Today the focus ring and tint land, the popup and menu row highlights and the `Grid` and `Tree`
      selection looks land, while the `Grid` and `Tree` row hover, the `MenuBar` item, the buttons' hover and
      press, the `ComboBox` hover and open, the `TagPicker` frame and the scrollbars' hot colour fade. Two
      coherent rules: every colour fade lands there (the reason written in the `Grid` and the `Tree`: no colour
      between two system colours), or only focus lands (the design system's sentence as written), which makes
      the selection and popup highlights fade there.
    - The design did not read: the compositor layers files, where the `TabControl` reorder glide and the
      overscroll are painted (the counter's places there are suspected), the tokens file, and whether an
      application outside this repository builds `ThemePalette` or `MotionPolicy` with designated initialisers.

- [x] **W5.15 `Expander` control.**
  - **Closed** at the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
    checks owed): every row below is ticked. What the item leaves open, and where it is kept, is in the Implementation
    record at the end of this plan.
  - **Moved whole from part 1.**
  - **Why**: the catalog has no collapsible section. An application builds one from a `Button` with the `Disclosure`
    variant, which animates only its chevron and exposes ExpandCollapse; "the application updates the state, content
    visibility and focus" ([controls guide](../../../docs/controls.md)). Every product therefore re-implements the
    header, the content toggle, the focus rule and the layout, and the content appears and disappears without motion.
  - **Change**: a new catalog control `Expander`: a header row (title, optional leading icon, optional trailing
    summary) and one content child, with `SetExpanded`/`IsExpanded`, a changed callback, and the caller-acknowledged
    mode of the disclosure contract in [controls and layout](../../UI/UI_ControlsAndLayout.md). It reuses
    `DrawDisclosureChevron` (`src/Controls/DxUi.Controls.cpp:1383`). On a toggle the layout commits once to the final
    state; the content is revealed or hidden through `W5.3` clip and opacity on `spring.spatial`, and the siblings
    below glide through `W5.5`, so no layout runs during the motion. Collapsed content leaves navigation, input,
    ticking, painting and the UI Automation tree (`W3.4`). The header exposes ExpandCollapse only, named from its
    title; Enter and Space toggle; focus moves to the header when focused content collapses. As a new control it lands
    with its catalog and factory entry, interaction tests, a populated gallery tile, a `docs/controls.md` entry and a
    design-system guideline and preview. A group that keeps only one section open is not part of this item.
  - **Assumes**: `A11`; the one exception to `A14`, at the developer's request.
  - **Gate**: interaction tests for pointer, keyboard and focus, and UI Automation ExpandCollapse state and events
    through the test client; an `Expander` above ten siblings added to `FX11`: one toggle starts one motion per moved
    item, 0 `Measure`/`Arrange` calls during the glide and 0 ticks after settle (`W0.1`); collapsed content shows 0
    ticks, 0 paints and no nodes in the snapshot; reduced motion lands at once; harness gallery captures at frozen
    progress 0, 0.5 and 1 in Light, Dark and High Contrast.
  - **Needs**: `W5.1`, `W5.3`, `W5.5`, `W3.4`. **Size**: M.
  - [x] The control is on this branch since 20 December 2026 (`9da24beb1`, `a73a2db35`), built by a worker from
    the conductor's choices: source files of its own (`src/Controls/DxUi.Expander.cpp`); the state changes at the
    toggle and only the picture moves (content that hides is still painted, clipped and fading, but already out of
    navigation, input and the UI Automation tree); the layout commits once and the reveal clips the content to the
    height shown; siblings glide only in a panel that opted in to layout transitions ("Opt-in per panel").
    - The surface: `Expander final : public Panel` with `SetContent`, title, leading icon and summary,
      `SetContentHeight`, `GetLayoutHeight`, `SetExpanded` (no callback), `RequestExpanded` (the user's path),
      the caller-acknowledged mode and the changed callback; collapsed by default; a 40 DIP header.
    - Where the worker left the conductor's brief, to confirm on the result: the chevron turns with the reveal on
      `spring.spatial` (not on `spring.control`), so that one toggle makes exactly one start; the clip and the
      opacity are applied in the `Expander`'s own paint, not through the content's `W5.3` setters, which stay the
      application's; the header has one height; the `Expander` owns the visibility of its content.
    - What the item's text gets wrong, found by the worker: the UI Automation tree is flat below the root, so
      the content's elements follow the header's element while expanded and are not its children (nesting them
      needs a structure like the radio group's); a `StackPanel` is laid out by the application, so "the layout
      commits once" there means the application gives the stack `GetLayoutHeight()` in the changed callback.
    - The gate as measured by the worker, in Debug: above ten siblings in a `StackPanel` whose layout
      transition is on, at 30, 60, 144 and 240 Hz, one toggle makes 1 start of the `Expander` and 10 of 10
      siblings glide; 0 arranges, 0 measures and 0 allocations during the motion (19, 37, 87 and 144 frames); 0
      ticks after the landing. The landing frame of a collapse invalidates one measure (the content is hidden
      then) and runs none. `FX11` itself is not changed: the scene is the test's own, on that fixture's schedule.
      Collapsed content: 0 paints and 0 ticks over 20 frames, no element in the snapshot. Reduced motion: no
      start, the content hidden in the call. Pointer, keyboard, focus and the UI Automation state and events
      through the test client pass on the window host. Two rows of the catalog ("Expander reveal", "Expander
      hover").
    - Seen failing first, by temporary breaks of the control: the gate, the collapsed content, reduced motion,
      the focus move, the window host's Tab and UI Automation tests. Not seen failing: the reversal, the
      acknowledged refusal, the height change in flight, the embedded UI Automation test.
    - The worker's runs, Debug only: its tests; the suites `Foundation`, `EditorControls`, `Accessibility`,
      `Control`, `NewControls` and `Rendering` whole before its last correction (one line: the header drew
      below the bounds it was given, which the frame verifier of `Animation` caught), and `Animation` whole
      after it.
    - [x] Not done by the worker, which stopped at its budget: the gallery tile and its captures at frozen progress 0,
      0.5 and 1 in three themes; any run in Release or with the sanitizer; `Embedded` whole; `Test-Changes.ps1`; the
      allocations of a toggle on the window host and the control's size. Reconciled on 23 December 2026: the tile is
      built (`d0faa0d63`) and the suites ran since; the allocations on a window host stay open under their own bullet.
    - [x] `./validate.ps1 -CompilerFree` FAILS on this branch since the control is in: "Gallery/catalog control
      count mismatch" (`docs/gallery/generation.json` says 35 controls, the catalog 36). Only a republished
      gallery with the new tile corrects it; it must be corrected before any push.
      - [x] `./validate.ps1 -CompilerFree` passes on `a0ef04820`, which holds the republished gallery: the receipt and
        the catalog both count 36 controls.
    - [x] A second reader read the control's first form on 20 December 2026 (nothing built or run) and found,
      most serious first (each is answered in the corrections below; until they were in, the control was not
      fit for a release):
      - While collapsed, the content is cut off from its `Expander`. Checked by the conductor in the code:
        `Expander::GetLogicalChildCount` answers 0 while collapsed, and every walk of `Panel` over its children
        counts its visits from that (host, hidden, flow direction, density, DPI, paint, tick). So a content set
        on a collapsed `Expander` before it is attached, the usual order and the tests' own, never gets a host:
        once expanded it cannot invalidate, asks no tick and lands every motion at once. A content that had a
        host keeps it when the collapsed `Expander` leaves that host, and writes through it after the host is
        gone. And a collapse paints nothing: the content vanishes at the toggle, where the specification says it
        fades. `PageHost`, the other class with logical children of its own, overrides each of those walks.
      - A content height that is measured (none set) is 0 at the first expand in a `StackPanel`, the use the
        documentation gives: a `StackPanel` never measures its children.
      - The clip around the content's paint is not popped if a content's paint throws.
      - Smaller ones: the title is cut at 60 % of the width whenever a summary exists, without an ellipsis;
        the summary's colour in High Contrast is a blend, not a system colour; bounds smaller than the header's
        parts draw outside the control; a disabled header is still hit; a held Enter toggles at the repeat rate;
        the callback can tell a state that did not happen; a collapse can lose the focus when the header cannot
        take it; `RequestExpanded` ignores its host argument; a second child can be added through `Panel`.
      - Two checks of the tests prove nothing: "the collapsed content takes no input" tests a point outside the
        control's own bounds, and the "0 ticks" of collapsed content held partly because the content had no host.
    - [x] Corrected on this branch on 20 December 2026 by a second worker, in three commits (`c796f9ff0`,
      `b7f884ac2`, `ab0ba08a6`) and 15 new embedded tests of the control (23 in all):
      - The content while collapsed (`c796f9ff0`). The `Expander` reaches its content itself, as a `PageHost`
        reaches its pages: host, flow direction, density, DPI and hiding go to the children the panel's walk
        does not visit, and a content that is collapsing is painted by the `Expander` under the content's own
        painting scope. On the first form, in the kept logs: a content set while collapsed had no host, asked
        0 ticks and was painted 0 times; 0 of the 38 frames of a collapse painted the content; a collapsed
        content heard no flow, density or DPI change; a collapsed `Expander` moved to a second host ended in an
        access violation, and with the sanitizer in a heap-use-after-free in `Control::SetBounds`. After: the
        four tests pass and the sanitizer reports nothing.
      - Measure, focus, keys and requests (`b7f884ac2`). A content with no set height is measured at the
        `Expander`'s width when it expands and when the layout height is asked: in a `StackPanel` the content
        is now arranged 17.3 DIP high and the callback reads 57.3 DIP. `RequestExpanded` refuses a host the
        `Expander` is not in, and tells nothing and answers false when the application moved the `Expander`
        during the toggle. A collapse whose header cannot take the focus clears the focus. Only the first
        child is a logical child: a second one added through `Panel` is neither painted nor hit. Enter and
        Space toggle at each key press, repeats included, as a `Toggle` does (the conductor read
        `Toggle::OnKeyDown`): over three held presses of each, both flip 6 times. `OnKeyUp` is no longer
        overridden. The figures on the first form (0 DIP, a collapsed state told that did not happen, 4 flips
        against 6) are the worker's report: those runs were not kept as logs.
      - The header's picture (`ab0ba08a6`). The summary takes its measured width up to 40 % of the text room
        and the title the rest, each ended by an ellipsis when cut: the title's ink now ends at x 261 and the
        summary starts at x 277. In High Contrast the summary takes the header's text colour: 0 pixels in the
        subdued colour. A header smaller than its parts draws nothing outside its bounds: 0 pixels outside at
        20 by 8 DIP and at 300 by 6 DIP. The two trimmed text layouts are made at the first paint and kept
        while their text, width and DPI hold, as a failed row's text is. The figures on the first form (x 167,
        185 pixels, 61 pixels) are the worker's report: those runs were not kept as logs.
      - Two findings of the reader changed nothing, for reasons the conductor accepts. A content whose paint
        throws: the library's rule ends the process there (the child `embedded-paint-callback-throw` of the
        suite expects exactly that), so no clip is left pushed. A disabled header: `HitTest` still answers
        it, but both hosts pass the answer through `IsControlEffectivelyInteractive` (read by the conductor)
        and go on to the control beneath; a test shows the `Button` beneath found.
      - The two tests that proved nothing are corrected: the point of "the collapsed content takes no input"
        is inside the content's place, while the collapse moves and after it; the tick test first expands
        and sees the content tick, and fails when the content's hiding is broken on purpose (kept log).
      - One assertion of the gate is wider, and why. "0 allocations in the frames of a toggle" now leaves out
        at most one frame per toggle whose allocations come with a text layout cache miss: the chevron's end
        glyph, whose layout the host released when the region paints of the toggle before went over its place
        without drawing it. Counted at 30, 60, 144 and 240 Hz: 4 allocations in 1 frame of an expand in
        Debug, 0 in Release, 0 for a collapse in both.
      - The worker's runs: the 23 tests in Debug, in Release and with the sanitizer (no report); the suites
        `Accessibility`, `Animation`, `Control`, `NewControls` and `Rendering` whole in Debug, `Accessibility`
        and `Animation` whole in Release; the control's two `Accessibility` tests with the sanitizer.
        `EditorControls` in Debug timed out once in `TestRichCodeBlockVisibleRangeOfTheLargestLayouts` (300 s;
        rich text, not this control), and that test passed when run alone. `Embedded` whole stopped at the
        caret tick test, which this branch corrects in `2847ab57c` (the worker's base was older).
      - Checked by the conductor: the library code of the three commits, read whole; the worker's kept logs
        (the failures and the sanitizer's report before the first commit, 0 failures and no report at the end,
        the gate's lines in both builds, the tests' printed figures); and on the tip the format,
        documentation, plan anchor, motion core, changelog and retained cache registry checks.
      - The control's size, read by the worker from the debug symbols: 568 bytes in x64 Debug (`Panel`: 400).
    - [x] The conductor's own build and runs of the corrected control (`b1bfedded`, 20 December 2026): the
      suites `Accessibility`, `Animation`, `Control` and `NewControls` pass whole in Debug and in Release, and
      `Embedded` passes whole in Debug with the control's tests in it (the gate: 19 animated frames at 30 Hz,
      37 at 60 Hz, 87 at 144 Hz, no layout pass and no allocation in a frame).
    - [x] The tooling check `Tools/tests/Test-AssignSetters.ps1` failed because of the `Expander` (11 of 13;
      the conductor's run on 20 December 2026; first seen by a worker): `SetExpanded` and
      `SetCallerAcknowledged` assigned without `Control::Assign` and were not on the reviewed allow list, and
      `SetTitle`, `SetLeadingIcon`, `SetSummary` and `SetContentHeight` were rows of no assignment gate.
      Corrected by the third worker (`4bf9e3d64`): `SetCallerAcknowledged` assigns through `Control::Assign`;
      `SetExpanded` is on the allow list with its reason (the focus leaves a collapsing content before the
      state is stored, and application code may toggle the section during that move); five rows added to
      the gate. 13 of 13 pass (the conductor's run on the merged tip); the worker ran the gate on the
      embedded host (162 setters) and on the window host, in Debug and Release.
    - Deferred to the plan of deferred tests (`T23` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026, by
      the developer's decision ("user visible only"). The runs it names belong to this branch's final proof round. Not
      done for the corrected control:
      - `Embedded` whole in Release: passes on `3d54cb0fe` (20 December 2026), with the control as first
        corrected; the second corrections run in the round after it.
      - The allocations of one toggle on the window host: only the embedded gate above counts them.
      - What a content draws in its overlay pass is not painted while it collapses (read in the code by the
        worker and by the conductor; no test): it ends at the toggle, not with the fade.
      - The sanitizer on the suites (only the control's own tests ran with it), and ARM64.
    - [x] A second reader read the corrected control on 20 December 2026 (`71eb52305`; nothing built or run).
      Its verdict: fit to ship after corrections. It found no memory or lifetime fault on the paths an
      application drives, and every finding of the first reading corrected or rightly left. What it found,
      each read by the conductor in the code afterwards:
      - A collapse overlaps the siblings where they do not glide. The layout commits at the toggle, so in a
        panel whose layout transition is off (the default) the siblings below jump up at once, while the
        content keeps its expanded place and fades there for the length of the spring (about 0.6 s), painted
        under them: a sibling with no fill of its own, the next `Expander`'s header for one, is drawn over
        the fading content. Read in `ArrangeContent` and `Paint`; no picture taken yet.
      - Every frame of the header's hover and focus motion repaints the whole `Expander`, its expanded
        content included: `Expander::Tick` invalidates the control and the content for any field that
        moved, not only for the reveal. Not measured.
      - Enter and Space toggle whatever the modifiers. The window host gives a system key press to the
        focused control with Alt set, and leaves the character that follows to the system: Alt+Space
        toggles the section and opens the window menu. Read in the code, not run.
      - Smaller ones. `SetExpanded` writes the state before calls that can re-enter, and a return there
        leaves the reveal's rest on the old state (an expanded content that is not painted until the next
        toggle). A second child added through `Panel` is still ticked by the host and counted in the painted
        extent, against the specification. The summary's kept width ignores the text format (one paint with
        the old font's width after a font change). A content set while a collapse moves is shown for the
        frames that remain. The `Expander`'s own paint of a collapsing content does not pass through the
        panel's diversions (a content on a composition layer of `W5.9`: suspected, not confirmed).
      - Tests. The gate's wider assertion sets no bound on the allocations of the frame it leaves out; the
        landing frame's invalidations are counted and never asserted; the UI Automation state event is
        checked as "at least once", not "once"; the two catalog rows have no content, so the frame verifier
        never sees a collapse; the disabled header's check passes through the parent's filter.
      - Texts. The specification says a measured parent asks `GetLayoutHeight` (none calls it: they measure
        the `Expander`) and that a collapsed content is not arranged (it keeps its expanded place); no text
        says that what a content draws in its overlay pass ends at the collapse; the design system page
        leaves out the focus rule for a header that cannot take the focus.
    - [x] A third worker corrected these on 20 December 2026 (`9bc169aa4`, `b1f6e779e`, `4bde9b51d`, then the
      setter commit above), each defect shown first by a test that fails where one could be written. The
      conductor's choices, the first confirmed by the developer on 20 December 2026 (below):
      - The overlap: a collapse moves only in a parent whose layout transition is on; elsewhere it lands at
        once (the content is hidden at the toggle). An expand moves everywhere. One limit stays and is
        written in the texts: when a panel further up does not glide either, what lies below that panel
        still jumps.
      - The keys: a press with Alt held is left to the system, as the `Grid`, the `Tree` and the password
        reveal of a `TextField` already do. Ctrl and Shift change nothing.
      - What is built, with the figures of the tests seen failing first (the worker's kept logs, read by
        the conductor):
        - A frame of the hover repaints the header alone: 12,800 pixels and no paint of the content, where
          it was 52,160 pixels with the content painted in each of 15 frames. A frame of the focus ring
          repaints the header and the ring's reach (13,760 pixels); the content is still painted in those
          frames, because the ring reaches 3 DIP into its top edge. A press and a release repaint the
          header alone.
        - The collapse rule is one condition, `Expander::CollapseMoves`: the direct parent is a
          `StackPanel`, a `FlexPanel` or a `FormPanel` with its layout transition on. Before, a collapse
          in a panel that does not glide drew 129,616 pixels of its content over the next section during
          40 frames; now none, and no frame is asked. A transition turned off while a collapse moves
          lands it at the next tick.
        - Alt+Space on the header toggles nothing and reaches the system.
        - A toggle re-entered from application code ends in one state: the state and the reveal's rest are
          written together before any call that can run application code. Before, a section taken off
          its view inside an expand stayed expanded with its content never painted.
        - A second child added through the panel base is hidden when the section takes a content, joins a
          host or toggles: it was ticked in 20 of 20 frames and widened the painted extent from 163 to
          311 DIP. One limit, written in the specification: a child added while the section is on its
          host shows until the next of those three events.
        - A content set while a collapse moves is never shown (it was, in 37 of 60 frames).
        - The summary's cached width also compares the text format (read, no test: no public call changes
          the small font of a test host). The content's clip is popped when a content's paint throws.
        - The gate tests now require one text layout creation and at most 4 allocations in the frame that
          draws the chevron again, at most one invalidation at a collapse's landing and none at an
          expand's, and one state event for each toggle on the window host.
      - Read and left as it is: a popup layer placed inside the content paints its children in their own
        layer, which the reveal's clip and fade do not reach.
      - Earlier tests whose scene changed: the catalog's two reveal rows and the window accessibility tests
        hold the section in a `StackPanel` with its transition on, so that a collapse still moves there.
      - The worker's runs: the control's 28 tests and the suites `Accessibility`, `Animation`, `Control`,
        `NewControls` and `Embedded` whole in Debug; the control's tests, `Accessibility`, `Animation`, the
        motion catalog and both assignment gates in Release; the control's tests and its two window
        accessibility tests with the sanitizer, no report.
      - Checked by the conductor: the library change, read whole; each kept log of a test failing first;
        format, documentation, plan anchors, motion core, changelog, retained cache registry and the
        setter check on the merged tip (76 `Row` lines in the catalog).
      - [x] The conductor's own build and runs (`90d1512e7`, 21 December 2026, the RTX 5080): the suites
        `Accessibility`, `Animation`, `Control`, `NewControls` and `Embedded` pass whole in Debug and in
        Release; the conductor's logs repeat the worker's figures for the tests 24 to 28 (a hover's 15
        frames at most 12,800 pixels each and no content paint; a focus change's at most 13,760; no
        pixel of the collapsed content where the next sibling moved to; no tick asked by hidden
        children); the setter check passes (13 of 13).
      - Deferred to the plan of deferred tests (`T24` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026,
        by the developer's decision ("user visible only"). The runs it names belong to this branch's final proof round.
        Not done: the sanitizer on the merged tip; the allocations of one hover on the header (no test counts them);
        the input's own frame, which the host still repaints wider than the header (52,160 pixels for a hover, the
        whole view for a focus change: the host's whole-control hover change and focus change, listed with W5.4).
      - [x] Decided by the developer on 20 December 2026 ("Yes, land at once"): a collapse lands at once
        in a panel that does not glide its children, as built; it keeps its motion only where the direct
        parent glides. A collapse that keeps its fade everywhere is not taken.
    - [x] Found on the way, older than this plan: `Button`, `Toggle`, `Checkbox` and `RadioButton` act on
      Space (and all but `Checkbox` on Enter) whatever the modifiers, so Alt+Space on a focused one acts
      and also opens the window menu. The developer asked on 20 December 2026 to correct it in this work
      ("Do this task here"); corrected on this branch by the conductor (`b1bfedded`):
      - `Button`, `Toggle`, `Checkbox`, `RadioButton` and `ColorSwatch` (the same handler shape) report a
        press with Alt held as not handled. That covers Left and Right of a `Toggle` and a `Checkbox`, which
        swallowed Alt+Left and Alt+Right; a `Checkbox` keeps its indeterminate mark. Ctrl and Shift change
        nothing; a `Button`'s drop-down keys (F4, Alt+Down) stay. The rule is in the input specification;
        one changelog fragment.
      - One test (`TestAltHeldKeysAreLeftByButtonLikeControls`, suite `NewControls`): each control with Alt
        in the modifiers, the window host's own system key message on a focused control, Alt+Down on a
        drop-down `Button`, and the same keys without Alt.
      - [x] Seen failing first (the conductor's run in Debug on `1829dc955`, a commit that holds the test
        alone on the code before the correction, kept on the local branch `pm2/alt-keys-tests-only`): with Alt
        held, of Space, Enter, Left and Right a `Button` handled 2, a `Toggle` 4, a `Checkbox` 3, a
        `ColorSwatch` 2 and a `RadioButton` 2, their callbacks ran, and the `Checkbox` lost its indeterminate
        mark. The test stops at its first requirement, so the window host's part of it did not run there.
      - [x] The conductor's runs on the corrected code (`b1bfedded`, 20 December 2026): the suites
        `NewControls`, `Control`, `Accessibility` and `Animation` pass whole in Debug and in Release, and
        `WindowHost` whole in Release. In both builds the test reports no key handled with Alt held for each
        of the five controls, no callback, and the `Checkbox` still indeterminate.
      - [x] The same gap in a non-editable `ComboBox`, which opened its list at Space and Enter with no look
        at Alt: corrected with the open look (`90d1512e7`). Its test was seen failing first on the
        worker's base (Alt+Space and Alt+Enter each opened the list) and passes; the rule and the changelog
        fragment name the `ComboBox`.
      - Moved to the plan of older faults (`F19`) on 23 December 2026, by the developer's decision on older faults. The
        same gap in the `MenuBar`, which activates at Space and Enter (its keys belong to the menu suites, which take
        the focus: not assigned).
      - [x] Found by the conductor on 21 December 2026, read in the code and not run: Alt+F4 does not reach
        the system while a `ComboBox` with items or a `Button` with a drop-down has the focus. Both open
        their list at F4 whatever the modifiers (`ComboBox::OnKeyDown`, `Button::OnKeyDown`), the window
        host sends a system key press to the focused control first, and a handled press is not passed on:
        the list opens and the window stays. The correction of the Alt keys above kept "F4" as a drop-down
        key without asking for Alt up: the conductor's oversight.
        - [x] Corrected by the conductor on 21 December 2026 (`e957801c8`): F4 opens a `Button`'s
          drop-down, and opens and closes a `ComboBox`'s list (editable or not), only while Alt is not
          held; Alt+Down and Alt+Up stay. Two tests, each also through the window host as its own
          system key message; the rule's sentence and the changelog fragment corrected.
        - [x] Built and run by the conductor on 21 December 2026. On the code before the correction
          (`a789997b3`, the two tests alone on it) the suites `ComboBox` and `NewControls` fail at the
          two tests: the `ComboBox` handled 12 of 12 presses of F4 with Alt held and toggled its list
          12 times (2 of 2 through the window host); the drop-down `Button` handled 3 of 3 and opened
          3 times (and once through the host). On `d4d109dfc` neither handles any, and both suites
          pass whole in Debug and in Release. Not run: the sanitizer.
        - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
          the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
          under the sanitizer.
    - [x] The gallery tile and its captures at frozen progress 0, 0.5 and 1 in three themes: built by a
      worker and on this branch since 21 December 2026 (`d0faa0d63`).
      - Three tiles at the end of the sheet (`Expander / Collapsed`, `Half revealed`, `Expanded`), each an
        `Expander` with a label and a button as content, directly in a `StackPanel` that glides, above one
        sibling. The collapsed one shows the leading icon and the summary.
      - The gallery's themes reduce motion, which lands a reveal at once, and no seam that existed could
        hold one half way. One diagnostics-only seam was added (`Detail::SetExpanderRevealFrozenForTest`):
        the paint of one `Expander` takes a given reveal value; the state, the layout, hit testing and the
        ticks do not read it. So the half-way picture is the paint at 0.5, not a frame of the motion's own
        path: the motion catalog's rows prove that path.
      - The receipt (receipts archive, `W5.15/gallery-tiles/`): the three
        tiles at 100, 125, 150 and 175% in the light, dark and high-contrast themes on WARP in Release, the
        same pictures at two runs; the 282 earlier tiles of the sheet unchanged at 100% in the three
        themes. Measured at 100% (dark and high contrast): the content's ink ends at row 81 at 0.5 (103 at
        1, none at 0) and the sibling's top row is 56, 88 and 120 at 0, 0.5 and 1; the label's contrast at
        0.5 is half its contrast at 1; the chevron is turned 45 degrees.
      - Checked by the conductor: the seam and the tile, read whole; four of the nine kept pictures opened
        (half revealed in dark and light, expanded in light, collapsed in high contrast); the quick checks.
      - [x] The conductor's own build and runs (`d4d109dfc`, 21 December 2026, the RTX 5080): the seam and the
        tiles build in Debug and in Release; the suites `Animation`, `NewControls`, `Control`,
        `Accessibility` and `Embedded` pass whole in both.
      - [x] Not done: the pictures at 125, 150 and 175% opened by nobody (hashes and the two-run comparison
        only); the suite `Gallery`, which takes the focus (with the developer's agreement); the focus
        mark in High Contrast, which no tile shows.
        - [x] Opened by the conductor on 24 December 2026, from the review tiles the republish captured: the half
          revealed tile at 150% in light and at 175% in dark, the expanded tile at 175% and the collapsed one at 150%
          in High Contrast. They show what the tiles at 100% show: the content half faded above a sibling half way, the
          chevron half turned, every border whole. Not opened: 125%, which that capture did not take. The suite
          `Gallery` passes in Debug in the focus-taking batch of the final proof (on `a0ef04820`; "The final proof of
          this branch", under the checks owed). A picture of the focus mark in High Contrast is `T43` of the plan of
          deferred tests.
      - Moved to the plan of older faults (`F18`) on 23 December 2026, by the developer's decision on older faults.
        Seen in the pictures, not new: in the light theme a standard `Button` at rest has no fill or border that the
        eye tells from the card under it (the tile `Button / Standard` shows the same), so the cut through the
        content's button at 0.5 shows in dark and in High Contrast only. A matter of the light theme, not of this item;
        not assigned.
    - [x] The gallery under `docs` is republished once by the conductor, on the final tip of this branch (the
      count above; other changes of this branch alter the sheets too). The suite `Gallery` takes the focus
      and is owed for the new tile (with the developer's agreement).
      - [x] Republished on 24 December 2026 (`a0ef04820`, a worker's commit made in a folder of its own: the
        integration folder holds an untracked file, which would have marked the receipt's source as changed):
        `gallery.ps1 -PublishDocs` in Release from `d3f63ec54`, whose code is that of the final proof (`a0fe3fe6a`)
        with plan text. Eight files under `docs/gallery` and nothing else. The receipt says Release, an unchanged
        source, that commit and 36 controls. A second capture gives the same six pictures byte for byte. The five theme
        sheets grow from 1,600 by 4,416 to 1,600 by 5,134 pixels; the embedded picture is unchanged. The conductor
        compared the receipt and the hashes of both captures itself, looked at the light sheet whole and at review
        tiles at 150 and 175%, and ran the seven quick checks and `./validate.ps1 -CompilerFree` on that commit: all
        pass. The suite `Gallery` passes in Debug in the focus-taking batch of the final proof ("The final proof of
        this branch", under the checks owed).

- [x] **W10.4 DxUi-owned GPU backend (conditional).**
  - **Moved whole from part 1.** Its condition as written: after `W4`, the `W0.7` hardware receipt still attributes at
    least half of dirty-frame CPU to `d2d1` and `dwrite`; otherwise the item is closed unbuilt. Since then `W4.1` and
    `W4.2`, which it needs, were closed unbuilt after the `W4.0` no-go, so no retained command list exists for its
    translating sink to read, and `W4` ended with `W4.10`. Whether the item is closed unbuilt, or restated with a new
    condition and a new source of draw operations, is the developer's decision (to confirm). **Decided by the developer
    on 23 December 2026 ("Yes, close it"): the item is CLOSED UNBUILT**, by its own rule and because nothing exists for
    it to read; it is not restated and not moved to a plan of its own. What follows is kept as it was written, for the
    record. The hardware attribution method of the performance specification still names the item as what its receipt
    was the input to: left as written.
  - **Why**: Direct2D's per-primitive CPU submission remains after `W4`.
  - **Change** (as written in part 1): controls keep authoring with Direct2D; a translating `ID2D1CommandSink` turns
    retained command lists into instanced D3D11 draws: signed-distance quads for rectangles, rounded rectangles,
    borders and shadows; text from a DirectWrite-rasterized atlas; images as textured quads; anything unrecognized
    rasterized by Direct2D into an atlas tile. Spike, two weeks: rectangles, rounded rectangles and Latin text on
    `FX5`. Prerequisite: an explicit state set-and-restore rule for drawing on a borrowed D3D11 context in
    [embedded rendering](../../Rendering/Rendering_EmbeddedD3D11.md), drafted before the spike.
  - **Assumes**: `A2`, `A4`.
  - **Gate**: go only with ≥ 3× lower hardware CPU per dirty frame on `FX5` and the antialiasing differences accepted
    in a harness gallery review of the `FX5` and `FX12` captures; exact BGRA parity is not claimed.
  - **Needs**: `W0.7`; `W4.1` and `W4.2` (closed unbuilt). **Size**: L.

- [x] **Tab drag picture (`TabControl`).**
  - **Closed** at the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under the
    checks owed): every row below is ticked. What the item leaves open, and where it is kept, is in the Implementation
    record at the end of this plan.
  - **Added by the developer** on 12 and 13 December 2026, outside the 92 items of part 1.
  - **Why**: a dragged tab has no picture today, the order changes at every tab the pointer passes, a cancelled drag
    leaves the order changed, and keyboard users cannot reorder tabs.
  - **Decisions**: "Lifted tab": an opaque copy with the popup shadow, held to the strip's row, the grab point kept.
    "Once, at the drop": one reorder, one layout, one `onTabReordered(original, final)` at the drop; none for a cancel
    or a drop at the start. "Escape only": Escape or a lost capture cancels; a release anywhere drops at the gap. "Yes,
    add the keys": Ctrl+Shift+Left and Right move the selected tab one place, mirrored right to left, only while
    reordering is enabled (`TabControl::SetTabReorderingEnabled` (`src/Controls/DxUi.Controls.cpp:10762`)). "Yes, keep
    it": finger and pen drag tabs as today; untested on a real touch screen.
  - **Change**, in five slices:
    - [x] 1: one reorder at the drop, Escape and every change of the tabs or of the control cancel, the strip scrolls
      near its edge (`TabControl::TickDragAutoScroll` (`src/Controls/DxUi.Controls.cpp:11608`))
      ([fragment](https://github.com/RedSalamanders/DxUi/blob/76dfd0b6fe2a54915b5a859657ad56abd69551b5/Changes/2026-12-13-tab-drag.md)). Left open: a DPI change ends the drag through the bounds
      change only, with no code of its own; `EnsureSelectedTabVisible` is not guarded during a drag (no test shows a
      jump); touch and pen reach the same handlers, and no test drives them.
    - [x] 2: the other tabs glide aside (the `TabControl` reorder glide of `W5.5`). Built and on this branch since
      19 December 2026, with the conductor's runs (see `W5.5`).
    - [x] 3: the lifted tab's picture in the main surface, with the design system page and the gallery.
      - [x] Built in three parts, each a worker of its own. The picture that follows the pointer is ON THIS BRANCH
        since 23 December 2026: nine commits, the second worker's five (`8ac62b6fa`, `30ef77bb8`, `5c254c549`,
        `70edbe815`, `145e4db69`) and the third worker's four (`3ec4b706d`, `410b03d3b`, `cd81cc417`, `6a009882d`); the
        fifth met the texts' corrections on one line, the `TabControl` row of the guide, joined by the conductor with
        both kept. The conductor's own run on `6a009882d` in Debug on 23 December 2026, with a proof round and a worker
        building, passes the seven quick checks, the suites `NewControls`, `Control`, `Accessibility` and `Rendering`,
        and six groups of the embedded program with no failed line (the tab reorder glide whole, the control motion
        catalog, reduced motion, unseen motion, the animation request and the page transitions); `Animation` failed on
        one test for a cause that is not the picture (the hovered fields' colour in High Contrast, recorded with that
        item) and passes whole on `107931646`. Release and the sanitizer are owed at the final round. Its travel to the
        slot at a drop or a cancel is ON THIS BRANCH since 23 December 2026 (below); the two gallery tiles with the
        design system page are ON THIS BRANCH since that day too (below).
        - [x] The gallery tiles and the design system entry (`838bd528a`, `ad8b16632`), built by a worker and picked
          onto this branch on 23 December 2026: the tiles `TabControl / Reorder drag` and `TabControl / Reorder drag
          (right to left)`, each captured in a window of its own and placed last on the sheet, so that no earlier tile
          moves; the test `TestGalleryDraggedTabTiles` in `Rendering` (Light and High Contrast, both directions, 100
          and 150%: two captures equal in every pixel, the gap in the strip's colour, a shadow beside the picture in
          Light and none in High Contrast, a square corner in High Contrast); and the design system's "Reorder" entry
          rewritten (it said that a drag shows the tab in its target slot, which is no longer true). No change under
          `src`. The worker's runs: the whole `Rendering` suite in Debug passes; every tile of the gallery captured
          twice in Release, in five themes at 100 and 150%: 1,000 of 1,000 identical; the `TabControl` tiles twice in
          Debug from 100 to 200%: 75 of 75. Looked at by the conductor: the eight pictures (the lifted tab over the
          next one, the gap, the passed tab in the first place; rounded corners, a thin border and a soft shadow in
          Light; square corners and a full border in High Contrast), and the entry against the specification. Not shown
          able to fail: the new test under a temporary fault. Seen, older: in the gallery's High Contrast theme the
          border `383838` on black is faint (the colour that theme derives for every border). Open: the sanitizer and
          Release at the final round, and the publishing at the close. The conductor's own run on `ad8b16632` is
          recorded with the join's order (`W5.14`, the low faults of the host change).
        - [x] The travel (nine commits: `ea788dcd1`, `1f3295d08`, `08080a010`, `b5814f78f`, `71dcfa9f9`, `25f647793`,
          `c7076d047`, `2bac655c9`, `66f4e283a`): at a drop or a cancel the picture travels along the strip from where
          it was let go to the tab's slot under `spring.spatial`, then is released; after Escape, a lost capture or
          reordering turned off it goes back to the slot the tab came from; under both forms of reduced motion it lands
          at once. The reorder callback runs in the release's call, while the picture travels; a left press on the
          strip lands the travel, then acts as a press. The worker's choices, told to the developer: the spring's
          overshoot is kept (it passes the slot by 2 percent, 1 DIP on a travel of 98, and comes back, as the gliding
          tabs do); a drop in place travels the short way from the pointer's place, and not at all when the picture is
          under half a device pixel from its slot; reordering turned off in mid-drag travels back.
        - Answered by the developer on 24 December 2026 ("Stop at the slot"): built in `436a4102f`. The picture stops
          where it first reaches its slot and is released by the tick that finds its spring there, so no frame draws
          it past the slot; the tabs that glide out of its way keep their pass. `D10` of the plan of deferred tests
          has the detail.
        - An independent review by reading of the first four commits found no High fault and no unsafe read, and asked
          three corrections, made by a second worker: the specification said the callback ran before the travel started
          (it now says it runs while the picture travels); "ends in the call that hides the window" was not true of a
          native hide (the text is exact now); and a probe kept a pointer to the travel's field after the picture's
          release (the picture's destructor tells the probe to forget it; a test fails by name on the code before). The
          conductor read the second worker's whole source change (a probe function, the destructor, one test access,
          comments) in place of a second review.
        - Proofs by the second worker: the picture is drawn where its rectangle is, at 96 and 144 DPI in both reading
          directions, with the gap in its slot and a landing frame equal to a strip never dragged; the control can be
          destroyed, or moved to another host, in the travel's own request, for the four call sites and five ends; in
          High Contrast the edge is the border, square, with no shadow; the strip is final during the travel (the
          pointer and UI Automation see the final order, a right press does not land the picture, a scroll carries it
          with its slot); the control motion catalog holds the travel as a function of its own, in its three themes.
          Temporary faults that fail by name: the draw removed, the travel removed (the catalog), a picture never
          released, the paint counter not noted, a press that does not land it, another tab selected, a hidden window;
          the lifetime test removed in each of the four functions gives a sanitizer report of a read after free, and
          the same build without a fault gives none.
        - Deferred to the plan of deferred tests (`T26` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026,
          by the developer's decision ("user visible only"). Not shown able to fail:
          `TestTabTravelReducedMotionLandsAtOnce` passes with the travel absent (a guard); "view hidden" in the test of
          the ends (with two releases removed the picture still went, by a path not sought); no fault was tried against
          the High Contrast test or the "strip is final" clauses; a release one frame early is seen by the catalog
          only; the lifetime faults were tried with the control destroyed, not moved to another host. No test, from the
          review's list: a drop while the control is not seen or scrolled out in flight, and a hide or a minimise of a
          real native window (the test calls the landing of unseen pictures directly).
        - The conductor's own run on `66f4e283a` in Debug on 23 December 2026, with three workers building: the seven
          quick checks pass; the suites `NewControls`, `Control`, `Accessibility`, `Animation` and `Rendering` pass
          whole; six groups of the embedded program end with exit 0 and no failed line (the tab reorder glide whole,
          with the travel's tests; the control motion catalog, which prints "PASS the dropped tab's picture"; reduced
          motion; unseen motion; the animation request; the page transitions). Release and the sanitizer are owed at
          the final round.
        - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
          the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
          under the sanitizer. The gallery is published with the lifted tab's tiles since 24 December 2026
          (`a0ef04820`, recorded with the `Expander`).
      - [x] The picture, first worker (23 December 2026, one commit on its own branch, not picked): a retained picture
        of the dragged tab, opaque, with the popup's shadow baked into its bitmap, held to the strip's row and
        viewport, on whole device pixels; in High Contrast square corners, a full border and no shadow. A first
        independent review by reading said "integrate with follow-up" with one HIGH: the motion block was freed outside
        the control's tick, a null dereference when application code ends the drag inside a request made during a tick.
        The conductor did not pick it.
      - [x] Second worker (23 December 2026, five commits on the branch `pm2/tab-drag-lifted-picture-2`, tip
        `bda1640a3`, 13 files, not picked): joined with the tab gesture work of this branch (one lifetime test kept in
        the move); the HIGH corrected (the block is freed in the tick only; before it the new test ends in a
        segmentation fault, after it it ends a drag in five ways at each tick, 75 ends); the picture ended or made
        again at a DPI change, a lost device with a still pointer, a change of any of the six colours it draws with,
        another tab selected, a second press; tests of what a move repaints with and without a picture; the texts; the
        picture counted in the embedded statistics. Read by the conductor in its logs: four "before" logs fail by name
        and one stops at the crash; nine temporary faults each fail a test or the catalog row; one did not (admitted).
        Its runs on its tip: the glide group, the control motion catalog, the reduced-motion, unseen-motion,
        animation-request and page-transition groups, the suites `NewControls`, `Control`, `Accessibility`, `Animation`
        and `Rendering` in Debug; the glide group and `NewControls` in Release; the glide group under the sanitizer.
        - Its choices, to tell the developer: under reduced motion a cancel or a drop in place asks no tick, so the
          small motion block stays held until the control's next tick (the picture goes at once); another tab selected
          in mid-drag releases the picture at the next frame, the drag goes on in the slots, and the picture returns if
          the dragged tab is selected again; a second left press during a held drag ends the drag as a lost capture
          does, then acts as a press; a DPI change ends the drag.
        - A rule it did not keep: the format check downloaded the formatter (1.46 MB, from the pinned address, the same
          SHA-256 as the conductor's copy) because its folder had none; later briefs say to copy it first.
      - [x] Second independent review by reading (23 December 2026, nothing run): "do not integrate" until its first
        point is corrected. With a third worker since 23 December 2026 (branch `pm2/tab-drag-lifted-picture-3` on
        `bda1640a3`): Corrected by the third worker in four commits ("Read a dragged tab's picture again after the page
        is painted", "Check a TabControl again after a drag's application code", "Show that the dragged tab's picture
        tests can fail", "Say exactly where a dragged tab's picture is drawn and when it is tried"), seven files. Its
        source change was read whole by the conductor (a follow-up of a reviewed change: no third review); read in its
        logs: six "before" runs end in a sanitizer error, one test fails by name, and ten temporary faults each fail a
        test by name while the build without a fault passes.
        - [x] HIGH, verified by the conductor by reading: `TabControl::Paint` reads the lifted state at its top, paints
          the page, then uses that pointer to draw the picture. A page control's own paint can change state (hiding the
          view or replacing the device inside a paint is supported and tested): one that retitles a tab, turns
          reordering off or hides the view ends the drag and frees the state, and the paint then reads freed memory;
          one that only drops the retained pictures leaves no bitmap, which is dereferenced. New with this change. To
          correct: nothing held across the page's paint, the state read again after it; a test for each case.
          Corrected: the paint keeps a yes or no across the page; after it, it tests the control's lifetime, reads the
          picture again and draws it only when it is shown, was made for the device, the scale, High Contrast and the
          six colours as they are then, and the paint's context is still the host's. Before, under the sanitizer: a
          read of freed memory for a page paint that retitles a tab, turns reordering off or hides the view, and a null
          read for one that drops the pictures; after, each passes. A frame whose page paint removed the picture shows
          the gap alone and asks one repaint of the header band (a tick alone was refused by the frame verifier); the
          next frame is compared pixel for pixel with a view where the same change was made between two frames.
        - [x] Low: after a second press has ended the drag, only the lifetime and the host are tested, so a control the
          application disabled or hid in that end is still pressed and can select a tab. To correct. Corrected: the
          press ends there when the control or a control that contains it was disabled or hidden; the test fails before
          for the three cases.
        - [x] Low: a second press over the dragged tab is hit-tested against the restored order and can select its
          neighbour. The conductor's choice, to tell the developer: kept (a press always acts on the real order); the
          test asserts it and the specification says it. Asserted (tab 1 selected at the dragged tab's slot, tab 3
          elsewhere) and said in the specification; the behaviour is unchanged.
        - [x] Low: at a drag's start the move reads a member after the tooltip's hide request and before its lifetime
          test (reachability presumed). To correct. REACHABLE, shown by the worker, and corrected: with a tooltip
          shown, an embedded host asks for a frame inside that request, and an application that destroys the strip
          there gave a read of freed memory (kept as a log). The lifetime, the host, the gesture and the dragged tab's
          identity are tested after that call and after the repaint that follows; the second place has a test that was
          not seen failing.
        - [x] Low, text only: one failed capture lasts the whole drag, and a page picture that fades at the press
          counts against the same budget, so a tab dragged then can stay without its picture after the fade ends. Said
          in the specification; the code is unchanged, and no test makes a page fade use up the budget.
        - [x] Low, texts false or too strong: "only a slot change repaints" in the move's comment; the picture "above
          the lines" (it stops at them); "again only after a lost device" (any drop of the retained pictures); the
          comment of the unseen pictures' landing does not name this picture. All corrected. "Tried again" now names a
          lost device, a host with no size, a held redraw and a hidden window (read in the callers, not run); the
          statistics field's comment says that a value above 0 does not say that a page transition runs.
        - Deferred to the plan of deferred tests (`T25` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026,
          by the developer's decision ("user visible only"). Low, tests: no log shows failing the tests of the pointer
          following, of the gap, of every end's release, of a control never dragged and destroyed, of the clamp at the
          strip's edge; "released at once" is checked only after things settle; no test on a native window (a DPI
          change, a hide, a device loss): the last is not asked of the third worker. Done for the five tests: every one
          of the fourteen ends is now asserted "gone when the ending call returns", and ten temporary faults fail by
          name (a drop, Escape and reordering off, a lost capture; the grab point, whole pixels, the clamp; a tab drawn
          in its slot; a lower drag threshold, a block never released). STILL OPEN: the "destroyed in mid-drag" half of
          one test and the ends other than those four were not seen failing; no test on a native window.
        - Found right by the review: the motion block is freed in the tick only; every listed end releases the picture;
          no stale picture is drawn (device, DPI, High Contrast, six colours and the selected tab are compared before
          drawing); no endless tick; whole device pixels inside the strip's viewport in both directions; a move
          repaints the header band only, never the page; the repaints are declared to UI Automation and a tab's bounds
          stay its slot's; only private declarations are added. To tell the developer:
          `EmbeddedStatistics::pageSnapshotBytes` now also counts this picture, so a nonzero value no longer means that
          a page transition runs.
        - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
          the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
          under the sanitizer. What its tests leave is `T25` of the plan of deferred tests.
      - [x] Found by the second worker, this branch only, to correct with the travel: the picture a `TabControl` holds
        while its page cross-fades is not counted in the embedded statistics. Corrected with the travel on 23 December
        2026 (`ea788dcd1`): `EmbeddedStatistics::pageSnapshotBytes`, `retainedBitmaps` and `retainedBitmapBytes` count
        it (140,800 bytes held and 0 counted, by the worker's test on the code before).
      - Found by the third worker, OLDER (the call order is on `main` too, read by the conductor): the header divider
        is painted after the page and before the lifetime test, so a page control whose paint destroys the whole
        `TabControl` is not survived, drag or not (a read of freed memory in its log). Not corrected here, by the
        developer's decision on older faults: `F9` of the plan of older faults. One line would correct it.
      - [x] Seen by the third worker, cause not sought: a picture made again in another slot differs from the first one
        by 49 pixels (its guess: a tab place that is not on a whole pixel).
        - [x] Explained by a worker in the night of 23 to 24 December 2026, with a test (`4aed41be4`,
          `TestTabLiftedPictureEqualsTheTabInItsSlot`): not a fault. The picture's card is on whole device pixels,
          while a slot starts where the widths of the titles before it put it, and the title is drawn at that
          fractional place: at 100% the second slot starts at 168.595 pixels and its picture differs from the first
          slot's by 174 pixels in the worker's scene (the figure of 49 was not reproduced); at 150% it starts at
          252.893 and the two are equal. Against the tab at rest in its own slot the picture is equal in every pixel
          but the rounded top corners over the shadow and the side lines in the strip's last row (1 pixel a side at
          100%, 2 at 150%), which the test leaves out: those last-row pixels do change at the lift. A temporary fault
          (the picture made 0.4 DIP aside) fails the test by 309 pixels. The conductor's own run on `c24e09083` is
          recorded with the drag after a lost left release (the tab drag picture, the gesture follow-ups).
    - 4: the picture in a compositor layer: moved to the compositor plan with `W5.9` (22 December 2026).
    - [x] 5: the keys. Built by a worker and on this branch since 22 December 2026 (`819e122bf`, `baa59a0f3`), with the
      follow-up on the points of its review (`28783fd44`, `61fed6cb4`, `9a853a2f2`, `82fb9d1c7`, below). Open for what
      its last bullets name: Release and the sanitizer on the merged tip, and the events observed with a real client.
      - [x] What it does: while reordering is enabled and a tab is selected, Ctrl+Shift+Left and Right (Alt not held)
        move the selected tab to the place of the nearest visible tab on that side, mirrored in right-to-left, passing
        over hidden tabs, never wrapping. One press is one drop: one `ReorderTab`, one layout, one `SetOnTabReordered`
        callback with the starting and the final index, and what a drop publishes to UI Automation (the test compares
        the counts of one key move with one drop's; no UI Automation client observed the events). The moved tab stays
        selected, the focus stays, an overflowing strip brings the tab into view. Under full motion the passed tab and
        the moved tab glide (the reorder glide of `W5.5`, started from the places the fields hold before the model
        changes); under reduced motion, either form, both are there at once and no frame is asked. With reordering off,
        with other modifiers and with no selected tab the arrows select as before.
      - [x] The conductor's choices, built: at the strip's end the chord is handled and does nothing (so it never
        selects the neighbour instead); while a pointer drag shows its preview the chord is handled and does nothing.
        The worker's own: a pointer press still held without a preview is ended by a key move (its tab index would be
        stale; tested); the tab hover was reset by a key move (changed by the follow-up, below: the hover is found
        again).
      - [x] A fault found by the worker under the sanitizer and corrected in the same commit: `ReorderTab` lands the
        selection chrome, which asks a repaint; an embedded application can destroy the control there, and
        `DropDraggedTab` then ran `SyncLayout` on it (a use after free in `Control::RequestVisualContentPreparation`).
        One lifetime check before `SyncLayout`. A pointer drag's drop runs the same lines, so the fault is very likely
        older for a drop (not tested on the base); the check covers both.
      - [x] Seen failing first: five of the six new tests of the suite `Control` fail by name on the code before (the
        sixth states today's behaviour with reordering off: a guard), and the glide test of the `TabControl` reorder
        glide group ("both tabs are drawn where they stood"). The worker's runs on its final code: `NewControls` and
        `Control` in Debug and Release, `Accessibility` in Debug (before its last one-line check), the glide group in
        Debug and under the sanitizer, the six tests under the sanitizer.
      - [x] The conductor's own Debug build of the tip with both commits (`baa59a0f3`), 22 December 2026:
        `NewControls`, `Control`, `Accessibility` and `Animation` pass whole, and the `TabControl` reorder glide,
        control motion (86 rows, 246 runs, 0 failed), unseen motion and animation request groups of `Embedded` pass;
        its quick checks pass. Release and the sanitizer are owed to the round on the merged tip.
      - [x] Independent review (22 December 2026, by reading, nothing run): no blocker, no high; no use after free in
        the new path (each step that can run application code is followed by a lifetime check; the callback is copied
        before the call; the fields move with their tabs; an early return of the glide lands every field; a second key
        move, or one during a drag's settling glide, goes on from the value and velocity; AltGr falls through to
        selection).
      - [x] The review's points, taken by a follow-up worker in four commits (`28783fd44`, `61fed6cb4`, `9a853a2f2`,
        `82fb9d1c7`, 22 December 2026):
        - [x] Medium, new, re-read by the conductor: a selection change during the glide (a plain arrow or a click
          before it settles) makes the chrome, the separator gap, the divider gap and the focus ring jump by what is
          left of the glide: the moving indicator is interpolated between the tabs' places at rest and ignores the
          glide. Corrected (`28783fd44`): the moving chrome is interpolated between the two tabs where each is DRAWN
          (its place at rest moved by its glide, on whole device pixels), in the paint, the divider and the tick's
          repaint rectangle. Seen failing first (`TestTabReorderGlideChromeKeepsItsPlaceWhenTheSelectionMoves`, both
          flow directions: the chrome jumped from 10 to 80 DIP). Between two tabs the chrome lies under the titles, as
          in any selection change (the worker's choice).
        - [x] Medium, new: in an overflowing strip the moved tab jumps backward, then glides to where it already was
          (the fields hold places along the strip's content and the scroll that brings the tab into view is applied at
          once). The conductor's choice, told to the developer: a key move that scrolls the strip lands at once, with
          no glide. Built (`61fed6cb4`): whether the move scrolls is told before the model changes (the moved tab's
          place in the new order against the viewport, within half a device pixel), so a move that lands allocates
          nothing and asks no tick; the scroll offset is compared again after the layout, and a move that scrolled
          after all lands too. A glide in flight lands with it. Seen failing first
          (`TestTabReorderGlideKeyMoveThatScrollsLandsAtOnce`). The older check "brought into view" now compares with
          the viewport's edge (not tried on the base).
        - [x] Medium, new for the keys: a move toward the strip's start prints the passed tab's title over the selected
          tab while they cross (tabs are painted in the model's order and only the selected one has an opaque card). To
          build: the selected tab painted last while a glide is in flight. Built (`28783fd44`): while a tab glides, the
          selected tab is painted last, in a pointer drag too (a dragged tab's card is then painted with its tab, over
          the tabs that glide past it); a tab that glides takes no prepared chrome, whose place is a place at rest.
          Seen failing first (`TestTabReorderGlideKeyMovePaintsTheSelectedTabLast`: 7 frames toward the start with the
          neighbour's title over the card, at 96 and at 144 DPI). Found with it and corrected: the focus ring of a tab
          gliding in from the edge of an overflowing strip was drawn over the scroll button (11 of 34 frames; a tab cut
          by the wheel can glide back in without a scroll); the ring is clipped to the viewport and its own reach while
          tabs glide in an overflowing strip (`TestTabReorderGlideKeyMoveRingStaysInTheStrip`).
        - [x] Medium, tests: the retire test of a key move destroys the control at the first request, which is the
          selection's landing, not the glide's frames as its comment says; the chrome's assertions compare one formula
          with itself, so a paint that went back to the place at rest would fail nothing (a pixel test of region frames
          against whole frames is asked, at 96 and 144 DPI). Done: the retire test's comment is corrected and it has a
          second case; the embedded host joins every later request to the first, so the lifetime check after the
          glide's start stays a guard that no test reaches (the test says so).
          `TestTabReorderGlideKeyMoveRegionFramesMatchWholeFrames` compares region frames with whole frames at 96 and
          144 DPI (toward the end, toward the start, right-to-left, a plain arrow in mid-glide). It passes on the code
          before, so it was shown able to fail with two temporary changes of the paint, the source restored: the
          chrome's rectangle at rest (the test's own check fails) and the card at rest (the repository's frame verifier
          stops the run first, so the test's own check of the card's colour was not seen failing).
        - [x] Medium to low, OLDER than the keys: `TabControl::OnMouseUp` calls `EndReorderGlideDrag()`, which can ask
          a tick, then drops with no lifetime check between (reached by an embedded application that destroys the
          control in its repaint request, through a direct call; the embedded host's own input entry points defer that
          request). Corrected (`9a853a2f2`): a lifetime check after it. The sanitizer showed two more of the same kind,
          corrected with it: the capture release at the top of `OnMouseUp` (a window is told that its capture went,
          where the application may destroy the control), and `CancelTabReorderDrag` after its own capture release
          (Escape). Each is a read of freed memory on the code before
          (`TestTabReorderGlideCausesLetTheApplicationRetireTheTabs`, "the drop";
          `TestTabControlReorderEndsLetTheApplicationRetireTheTabs`, on a real window that does not take the focus,
          with a log of the run without the cancel's check). The two capture releases are unchecked on `main` too (read
          by the conductor); `EndReorderGlideDrag` came with this plan's reorder glide.
        - [x] Low: the indexes are not read again after the held press is cancelled (a capture release can run
          application code on a window host); the hover does not come back under a resting pointer after a key move,
          and the hover-only close button with it (the conductor's choice: the hover names a place and is found again
          after the move); a selection motion still in flight is cut by a key move (to state); an exact comparison of
          places can start a needless spring for a tab that does not move; the texts (no selected tab, what the
          callback may do, the user guide's omissions); tests missing for right-to-left, a hidden tab between the
          places, 144 DPI, a key move during a drag's settling glide, the chord with no selected tab and during a held
          close-button press. Done (`61fed6cb4`, texts in `82fb9d1c7`): the setting, the selection and the neighbour
          are read again after the held press and after a tooltip's end, and nothing moves when reordering went off or
          no place is left (`TestTabControlKeyboardReorderReadsTheTabsAfterTheHeldPress`, a real window: four cases
          failed before); the hover is the tab under the host's resting mouse after the move, its close button with it,
          and keeps its index when the host knows no position (`TestTabReorderGlideKeyMoveKeepsTheHover`, failed before
          at its first check: its tooltip, second hover and no-position parts were not seen failing one by one); a
          selection change in flight lands first, stated; the needless spring was NOT reproduced (108 moves with
          fractional origins and varied widths started none), and a difference under half a device pixel now snaps, the
          landing's own rule: a guard; the texts say what the callback may do and the rest; the missing tests are added
          and pass on the code before, as guards (right-to-left, a hidden tab between, 144 DPI; a key move during a
          drop's glide; no selected tab, and a held press on a close button).
      - Deferred to the plan of deferred tests (`T27` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026,
        by the developer's decision ("user visible only"). Not done by the worker: the UI Automation events of a key
        move observed with a real client; a pixel check of the gliding chrome (in the follow-up); an allocation count
        for a key move (by reading: a move during a glide reuses the fields, a move after landing allocates the motion
        block again); `Accessibility` after its last one-line check (the conductor's run above covers it). Not kept
        from the worker rules: chained git calls, no notes file.
      - [x] The follow-up worker's runs on its last commit: `NewControls`, `Control`, `Accessibility` and `Animation`
        whole and the reorder glide, control motion, unseen motion and animation request groups in Debug; `NewControls`
        and `Control` in Release; the glide group, its three new tests of `Control` and two older keyboard tests under
        the sanitizer. Its first three commits were each built in Debug with the glide group passing; the whole suites
        ran on the last. Not run by it: the whole `Embedded` suite (its paint change reaches a drag too), the glide
        group in Release. Not kept from the worker rules: no notes file, its budget passed (306,000 tokens).
      - [x] The conductor's own run on the tip with the follow-up, in Debug, on 22 December 2026, NOT complete:
        `NewControls`, `Accessibility` and `Animation` pass; the groups of the embedded program for the tab reorder
        glide, the page transitions, the control motion catalog (86 rows in three themes, 246 runs, 0 failed), the
        unseen motion and the animation request exit 0; the quick checks pass. `Control` stopped once at
        `TestButtonPreparedIconTextLayoutMatchesDrawTextW` (known to fail under load; three of three alone) and passes
        whole at its second run. `Rendering` stopped once at `TestGalleryTileCapturesAtScaleHaveScaledPixelSizes` (the
        window frame verifier: 20 pixels stale outside the region, under a `RichTextEditor`, in a 2400 by 7047 frame at
        144 DPI; three of three alone; cause not established; four workers were building at that time) and its second
        whole run was cut short by a reboot. On 23 December 2026 a second whole run of `Rendering`, on the tip with the
        prepared rows texts, failed at the same test with the SAME message (the same 20 pixels, the same rectangle, the
        same two colours), again with four workers building; `Control`, `Accessibility` and `Tree` pass whole there.
        Alone the test passes four times of four, and with the test that runs just before it two of two; the number of
        frames the verifier checks varies from run to run. Its cause was found by a worker on 23 December 2026 (below);
        OWED until the test is corrected: a whole `Rendering` pass in Debug by the conductor; Release and the sanitizer
        in the proof round. Closed on 23 December 2026: with the correction of the gallery tests on the branch,
        `Rendering` passes whole in Debug on `685e55a13` and on `e9a243e83`; on the second the two gallery tests print
        that each sheet was painted twice before its capture, the last two paints equal, and take 23 s and 56 s.
        Reconciled on 23 December 2026: closed in its own text; Release and the sanitizer ran in the round on
        `b5c09d4fe`.
        - The cause, established, and not a fault of the library: the 20 pixels are ClearType edge pixels of the four
          `$` characters of the two `$$` lines in the gallery tile that shows a formula as source text in the monospace
          font (five pixels a character). Windows draws some glyphs of a face and size a little differently just after
          the machine first uses them, or first uses them again after its font cache dropped them, and switches once, a
          fraction of a second later. The gallery's earlier frame drew the text in the first form, the next frame
          repainted only two other rectangles, and the verifier's whole repaint drew the settled form: so the presented
          frame shows "stale" pixels that no control changed. Read by the conductor in the worker's logs: two whole
          paints of the 144 DPI sheet from two processes, one cold and one warm, differ in exactly these 20 pixels, in
          the same rectangle, with the same two colours as both failures; and with Direct2D and DirectWrite alone, no
          code of the library, 10 of 90 faces at a new size changed once within 700 ms of their first use. This is the
          font effect the testing specification already names as an observation (`W7.5`); it had not been reproduced
          before, and not in this lasting form.
        - Not established: why it needs a whole suite or a busy machine (suspected by the worker: enough other fonts
          are drawn to push the face out of the cache), and no run of the worker made the test itself fail on demand (0
          of 22 tries; `Rendering` passed whole there twice). No commit of this branch is guilty; the check that can
          see it dates from 30 November 2026. A failure with these exact pixels and colours is this effect; another
          rectangle or colour is not covered by this finding.
        - [x] The correction is in the gallery test, the verifier untouched, as the testing specification's rule asks
          ("a test that draws a face in verified frames soon after its first use paints it once first"). Built by a
          worker and picked onto this branch on 23 December 2026 (`589a1fcdb`, `433410e91`: "Paint a gallery sheet once
          before its verified capture, so a font first used cannot fail it", "Say what is known of a font first used in
          verified frames"): before a capture the sheet is painted at its scale with nothing verified, each time on a
          device stack of its own, until two paints in a row are equal (five at most), and one line per scale says how
          many; in the scale test only where the verifier is on, in the 100% test in every configuration. Read by the
          conductor in the worker's logs: in both of its whole Debug `Rendering` runs the real effect appeared (paints
          1 and 2 of the 144 DPI sheet differ in 20 pixels, by at most 11 levels, in the rectangle and the tile of the
          failures) and the run passed; a temporary fault of the library (a border that changes colour with no repaint
          request) fails both tests by name; a first temporary fault (a slider) was not caught. Cost: the two tests
          take about three times as long in Debug. Known loss: a fault that shows only in the first paint of a sheet in
          a process is now printed, not failed. Not run by the worker: the sanitizer (the two tests took 18 s and 29 s
          there on 22 December 2026). The worker also found that one sentence of the earlier notes (a Direct2D device
          keeps a glyph's first image after the switch) is not supported by their logs; it is in no text.
          - [x] Found with it, older, corrected by the conductor (`b7e335b86` "End a gallery menu capture whose popup
            shows too late, instead of waiting for the watchdog"): the thread that drives a menu capture waited 1.2 s
            for the popup and then returned without closing the menu, so a popup that showed later held the run until
            the 300 s watchdog (seen once by the worker on the unchanged code; the correction above opens about three
            times as many popups in Debug). The driver now closes the menu on every way out, until the test's thread
            says the menu ended, and waits 10 s for a popup. Shown by a temporary wait of 1 ms: the scale test fails by
            its name ("gallery menu popup window appears") instead of stalling.
      - [x] Independent review of the follow-up's three code commits (22 December 2026, by reading, nothing run):
        "integrate with follow-up". No blocker and no fault found in the new code: the key move reads everything again
        after its two calls that can run the application; no path leaves fields held but neither glided nor landed (a
        wrong "no scroll" falls to the landing; right-to-left, hidden tabs between, a tab cut by the wheel, a second
        press and a tab wider than the viewport are handled); with the selected tab painted last every visible tab is
        painted once and the chrome once in each state, for one tab, the first, a middle and the last selected, a
        hidden selected tab and a selection out of range; an offset that rounds to no device pixel still gets its
        chrome; the ring's clip is pushed and popped on every path and leaves whole the ring of a tab inside the
        viewport; the hover's point is in the right space, right-to-left included; a snapped tab is drawn exactly at
        rest; no allocation in a frame or a pointer move (a key press makes two at most); the glide's repaints are
        declared.
      - [x] The second review's points, all OLDER than the keys and beside what the follow-up corrected, with a third
        worker since 22 December 2026 (in this order; the first three re-read by the conductor in the code):
        - [x] A release acts on an index, not on the tab pressed. A held press on a close button or on a tab is
          compared with the tab under the pointer by index, and nothing ends it when the tabs change (only hiding that
          very tab does): the application removes the tab whose close button is held, the next tab slides under the
          pointer, and the release CLOSES it. The review ranked it low; the conductor puts it first, for what it can
          cost a user. The same kind in the drop: `OnMouseUp` drops with indexes copied before the application ran
          inside `EndReorderGlideDrag()` (a tab removed there: another tab is moved and reported; reordering turned off
          there: the drop is made anyway; a wrong move, never an access out of range). To build: a gesture names its
          tab by identity, found again at the release. With it: the index passed to the callback is read before an
          invalidation that can run the application; the key move uses its `host` after application code with the host
          tested one step late. Built on 23 December 2026 (below).
        - [x] High in the review: `CancelTabReorderDrag` called by a change of the tabs or of the control (not Escape)
          releases the capture, which a native window is told at once, then goes on with no lifetime test, and so do
          eleven callers; two comments say nothing runs there. An application that destroys the control in that message
          during a programmatic change in mid-drag reads freed memory. The twin path (Escape) was shown by the
          sanitizer and corrected by the follow-up. The base classes' own lines after these virtuals are to be read and
          listed, not changed. Built on 23 December 2026 (below).
        - [x] Medium: a right button released during a left drag ends the gesture with no repaint and no glide back
          (the preview stays until something repaints, then jumps; in mid-glide tabs are drawn at wrong offsets). On
          `main` too. To build: a release of a button that did not start the gesture leaves the gesture, the capture
          and the preview alone, as the window host's own comment says. Built on 23 December 2026 (below).
        - [x] Low, new with the follow-up: the ring of the selected tab was clipped to the strip only while tabs glide,
          so after a key move and a wheel scroll that cuts the tab it came back over the scroll button at the landing
          (the unclipped ring at rest is older). Built by the conductor on 23 December 2026 (`a88e9b03b` "Cut a resting
          selected tab's ring at the strip's edge"): one condition less in the paint, so the clip holds whenever the
          strip overflows, at rest too; the fourth worker's test, which it saw failing on the code before ("over the
          button 1"), is added to the tab reorder glide group; the specification's sentence and a fragment say it. NOT
          compared: the gallery's pictures (a tile changes only if it shows a selected tab that a scrolled strip cuts
          while the keyboard cue shows; the gallery is republished at the close).
        - [x] Low, tests: the plain-arrow scene of the region-frames test samples no frame for the card's place; a
          comment of the ring test does not match its code; no test reaches the fallback where the prediction says "no
          scroll" and the layout scrolls (the move lands); no test reads the pixels of a pointer drag's chrome over the
          tabs gliding past. `TestTabControlReorderEndsLetTheApplicationRetireTheTabs` fails on the code before only
          under the sanitizer. None of these was addressed by the third worker.
          - Of these, the frame for the card's place and the "no scroll" fallback are deferred to the plan of deferred
            tests (`T29` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December 2026, by the developer's decision
            ("user visible only"); the chrome's pixels and the ring test's comment are with a worker on this branch.
          - [x] The chrome's pixels and the ring test's comment, done by a worker and picked in the night of 23 to 24
            December 2026 (`0d21fad23`): `TestTabLiftedPictureCoversTheTabsGlidingPast` (both directions, 100 and 150%)
            reads every pixel where the lifted picture lies over a tab gliding under it: 7,361 to 16,591 pixels tell
            the two apart, and none is not the picture's. A temporary fault (the picture at half opacity) fails it by
            name; the draw order itself was not swapped. The comment of `TestTabReorderGlideKeyMoveRingStaysInTheStrip`
            now says what the code compares. The conductor's own run on `c24e09083` is recorded with the drag after a
            lost left release (the tab drag picture, the gesture follow-ups).
        - Left as they are, stated: a mouse resting in a gap or past the last tab is not hovered when a key move puts a
          tab under it (the next mouse move corrects it); an unselected tab pressed and dragged at once shows titles
          overlapping while the selection still travels (the specification says so); under a rotation or a skew the
          ring is not clipped.
        - [x] Built by the third worker and picked onto this branch on 23 December 2026 (`0b907e919`, `0344ce293`,
          `78a095b62`, `8d000c962`: "Act on the tab that was pressed or dragged, not on the index it had", "Check the
          control's lifetime after a change of the tabs ends a reorder drag", "Leave a tab gesture alone when another
          mouse button is released", "Say what ends a tab gesture and what a release acts on"); the four apply with no
          conflict. A gesture now names its tab by the tab's own identity and finds it again at the release: a release
          or a drop acts on the tab that was pressed or dragged, or on nothing. A change of the tabs that ends a drag
          is followed by a lifetime test in every caller. A release of another button leaves the gesture, its capture
          and its preview alone. Two more faults were found and corrected with them: a tab retitled, made closable or
          hidden in mid-drag used its index after the drag's end had run the application (a read out of range when a
          tab was removed there); and a press armed its gesture on another tab when the selection callback changed the
          tabs. Read by the conductor in the worker's logs: on the code before, four tests fail by name, four clauses
          of the glide group fail, one test stops on an out-of-range read and one reads freed memory under the
          sanitizer. The conductor's own run on the tip with the four commits, in Debug, on 23 December 2026, with five
          workers building: `NewControls`, `Control`, `Accessibility` and `Animation` pass whole, and the embedded
          groups of the tab reorder glide, of the unseen motion, of the animation request and of the motion catalog end
          with no failure. OWED: Release and the sanitizer in the proof round.
          - Not shown able to fail, by the worker's own account: the host a key move left is asked nothing more (its
            test is a guard); the host tests of the drop; the sixteen causes that end a drag were not each seen failing
            (the sanitizer stops at the first).
          - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
            the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
            under the sanitizer.
        - [x] An independent review by reading (23 December 2026) said "integrate with follow-up": the three
          corrections do what they say, and it found no way for a release or a drop to act on another tab through a
          change of the tabs; the identity cannot collide in practice (a 64-bit counter per control, never reused);
          nothing is added to a paint, a tick or a pointer move, and the gesture's size is unchanged. Its points, the
          first four confirmed by the conductor in the code, with a fourth worker since 23 December 2026:
          - [x] Medium, a text, new: the specification now says that a press on a tab outlives a change of the tabs
            that leaves its tab shown. With reordering on, which is the default, that is false: such a press is a drag
            that has not started, and any change of the tabs, a retitle included, ends it (the release then does
            nothing). The conductor's choice, to tell the developer: the behaviour stays and the text is corrected, in
            the specification and in the fragment. Corrected by the fourth worker in the specification, the guide, the
            header and the fragment (below).
          - [x] Low to medium, older: a drag can start on a hidden tab. A selection callback that hides the tab just
            pressed leaves a gesture on it; a move of 6 DIP starts a drag of a tab of no width and the drop reorders it
            and calls the reorder callback. Corrected by the fourth worker: a press starts no gesture on a tab that is
            hidden or gone once the press has run the application (below).
          - [x] Low, partly new: the tabs are read after the press takes the capture, which tells at once another
            window of the thread that held it (application code), with no test after it; the close-button case reads
            the pressed tab there. Corrected by the fourth worker: the pressed tab is found again by its identity after
            the capture, and without a place no gesture starts (below).
          - [x] Low, older: a press on a tab or on a close button still closes or selects when the application disabled
            or hid the control in the release's own capture message. Corrected by the fourth worker: such a release
            closes, selects and drops nothing (below).
          - [x] Low, older, NOT checked by the conductor: the host is used after application code with no test where a
            tab closes (after its two callbacks), where a close-button press takes the focus, and where a lost capture
            asks its glide. Library-wide and recorded apart: the host's own capture release reads the host after the
            system call, so an application that destroys the HOST in that message is unsafe for every control. The
            three places were corrected by the fourth worker: the host the control left is asked nothing more (below).
            The library-wide part stays as recorded, and the second review found its twin in the hosts' own dispatch
            (below).
          - [x] Possible, new with the other-button commit: if a left release never reaches the control, a later right
            release now leaves the gesture, and the window host releases the capture without telling the control; a
            pointer move could then go on with a drag. No ordinary route to that state was found. Asked of the fourth
            worker only if a test can produce it. Not made by the fourth worker.
            - [x] The state IS reachable, as a worker showed in the night of 23 to 24 December 2026, and it is
              corrected for the `TabControl` and the `Grid` (`7991176ad`, "End a tab or Grid drag when its capture is
              gone and no button is down"; its fragment made exact by the conductor, `c24e09083`). The window host
              releases the capture after a button's release when the other button is not in the message's keys, and
              clears its captured control first, so the control is told nothing; the same holds after the application's
              own `ControlHost::ReleaseMouseCapture`. Neither control's `OnMouseMove` looked at the capture or at the
              buttons. Now the gesture ends through the control's own `OnCaptureLost`: at a right release when
              `MK_LBUTTON` is not in the keys, and at a move without `MK_LBUTTON` when no capture carries the gesture
              (`ControlCaptureAccess::CaptureCarriesGestureOf`, which counts a `ScrollPanel`'s forwarded capture and a
              contact's slot). A right press and release with the left button held changes nothing, as built. Tests:
              `TestTabControlDragEndsWhenItsLeftReleaseIsLost`, `TestGridDragEndsWhenItsLeftReleaseIsLost` (a column
              resize, a header reorder and both thumbs, by both routes) and two more causes in the embedded tab tests;
              read by the conductor in the worker's logs, each fails by name on the code before. Nine moves of existing
              tests, which continued a drag by a direct `OnMouseMove` with no key, now pass `MK_LBUTTON`; no check
              changed. What an application sees: code that drives a `Grid` or a `TabControl` itself passes `MK_LBUTTON`
              while the left button is held (the fragment says so). The conductor's own run on `c24e09083` in Debug in
              the night of 23 to 24 December 2026 passes: the seven quick checks; the suites `Control`, `Grid`,
              `NewControls`, `WindowHost`, `Animation` and `Accessibility`; the embedded groups of the host that goes
              with a running host change, the page changes, the High Contrast colours, the `Tree`'s reorder glide, the
              tab reorder glide, the small bounds and the control motions. Release and the sanitizer: with the final
              round.
              - [x] The `Grid`'s lifetime at the end of its gesture, corrected by a worker and picked that night
                (`b62f94bc0`, "Leave a Grid alone that a request destroys as its gesture ends"; the fragment's
                sentence, the conductor's, `e77197a5d`). `Grid::OnCaptureLost` takes its lifetime token before
                `FinishScrollPan` and tests it after it and after `SyncScrollbarAnimation`; `Grid::ApplyScrollMotion`
                tests it after its `Invalidate`, a third place the worker found (the end of a pan past the end reads
                the `Grid` there first). 21 cases, `--test-landing-drops gesture` (seven gestures by the three routes;
                a pan has the direct route only), also in the whole embedded program: an idle embedded view whose
                application destroys the `Grid` in the first request. Read by the conductor in the worker's logs: under
                the sanitizer the code before reads freed memory in the six thumb cases and in the two pans past the
                end; the other cases never read the `Grid` afterwards and pass before and after (the three "before"
                logs of the column resize prove nothing: its press missed the column's edge, corrected since); three
                temporary faults each bring back the reads they guard (6, 2 and 2 cases); the 21 cases pass one by one
                under the sanitizer and in Debug, as do the whole landing drops group, the `Grid`'s rows glide, the tab
                reorder glide, the unseen motion, the animation request and the control motion groups under the
                sanitizer, and the suite `Grid` in Debug. The source change (nine lines) was read whole by the
                conductor; no second review (a small follow-up of a reviewed change). Older, the same shape on `main`,
                not corrected here: the left release of `Grid::OnMouseUp`, a thumb drag's move and the press go on
                using the `Grid` after `SyncScrollbarAnimation` or `Invalidate` when the handler is called directly on
                an idle embedded host (`F22` of `OlderFaultsFollowUp_2026-12-23.md`). The conductor's own run on
                `a0fe3fe6a` (this branch with `main` merged) in Debug in the night of 23 to 24 December 2026 passes:
                the seven quick checks and all nineteen suites that take no focus, the whole embedded program among
                them. Release and the sanitizer: the final round, on the same tip.
            - An independent review by reading (the same night, nothing built or run) said "integrate after
              corrections". It found no route that ends a drag the user is still making in ordinary use: touch and pen
              moves carry the button, and their slot counts as a capture. To correct: `Grid::OnCaptureLost` goes on
              using the `Grid` after `SyncScrollbarAnimation` and `FinishScrollPan`, which can reach an embedded
              application's request (an older gap, to which the correction adds two routes, by direct calls on an idle
              embedded host): with a worker since that night, and this row stays open for it. The fragment said too
              much (a drag "no longer goes on", although it does while the host holds the capture; "nothing moved",
              although a column's width or a scroll position stays where the last move put it): corrected by the
              conductor. Stated: once the APPLICATION has released the capture, a drag ends at the next move without
              the button even if the user still holds it (a stale tooltip's wake with the stored keys, an embedded
              application's move without `MK_LBUTTON`, a hovering pen); inside a `ScrollPanel` any move ends the
              gesture once the capture is gone, as before.
            - Older, logged in the plan of older faults (`F21` of `OlderFaultsFollowUp_2026-12-23.md`): with the
              capture gone and no button held, the drag goes on in the `Slider`, the `Splitter`, the `ColorPicker`, a
              `TextField`'s selection, the `Tree`'s row drag and thumb, and a `RichTextEditor`'s selection.
          - Deferred to the plan of deferred tests (`T28` of `MotionTestGapsFollowUp_2026-12-23.md`) on 23 December
            2026, by the developer's decision ("user visible only"). Low, tests and texts: the test of the host a key
            move left proves nothing; one glide test accepts zero callbacks; no test changes the tabs (rather than
            destroys the control) inside the release's own capture message, nor reaches the host tests of the release
            and of the drop; the fragment names a right click only during a drag (during a held press it used to cancel
            the press; now the left release acts) and overstates what stayed on screen on a native window. Partly made
            by the fourth worker: a test changes the tabs inside the release's own capture message, every reorder
            callback is counted, and the fragment names the held press. Still open: the host tests of the release and
            of the drop.
          - Differences an application can see that the review listed and the texts do not say, small: a right release
            no longer releases a capture held through an overflow button; hiding a tab changes the selection before the
            capture is released; the reorder callback is not called when the moved tab is removed in the drop's last
            repaint request (the code before called it with a stale index); one more repaint when the moved tab went
            earlier in the drop. Noted beside: the `Grid` ends a column resize or a thumb drag on a right release,
            where `Slider`, `Splitter`, `ColorPicker`, `Expander` and now `TabControl` ignore it.
          - [x] Decided by the developer on 23 December 2026 ("Yes, ignore it"): while a `Grid` column edge or a scroll
            thumb is dragged with the left button, the release of the right button no longer ends the drag; only the
            left release ends it, as in the other controls.
            - [x] Built by a worker and picked onto this branch on 23 December 2026 (`4c1fbd329`, `b9596c445`: "Leave a
              Grid gesture alone when another mouse button is released", "State that a Grid gesture ends with the left
              button's release"): `Grid::OnMouseUp` returns at once for the right button, before any gesture code, as
              the `TabControl` does. Before, a right release cancelled EVERY pointer gesture of the `Grid` (one
              condition), whatever button began it; so the rule now holds for a column resize, both thumb drags, a
              header press and a header reorder drag. No gesture begins under the right button, and a cell or row press
              has no gesture (it acts at the press), so nothing changed there. Six tests on a window with sent
              messages; five fail by name on the code before and the sixth guards the plain right click (the same
              selection, the same menu request). The conductor's own run on `a13a58bc7` in Debug on 23 December 2026,
              with five workers building, passes: the suites `Grid`, `Control`, `Accessibility`, `Animation` and
              `WindowHost` whole, and the embedded group of the `Grid`'s rows glide; the quick checks pass. The `Tree`
              suite stopped in that run at a test of the motion fixture, for a fault of a test fixture that an earlier
              part of the gate introduced (recorded with the gate, corrected since); it is run again whole with the
              next picks. OWED: the whole suite under the sanitizer in the proof round (the worker ran the six tests
              there, and `Grid` whole in Debug and Release).
              - What an application can see: a left drag or a header press outlives a right click and its left release
                gives the whole result; `Grid::OnMouseUp` answers false, not true, for a right release during a drag; a
                right click no longer clears a left gesture whose own release never arrived (a lost capture still ends
                it).
              - [x] Open, to put to the developer: a right PRESS over a row during a left drag still selects that row
                and asks for its context menu, and a real menu takes the capture and so ends the drag. The `TabControl`
                ignores that press. The decision named the release, so the press is left as it was. Logged as a
                decision in the plan of older faults (`F4` of `OlderFaultsFollowUp_2026-12-23.md`).
              - The worker's reading of every other control, nothing changed: the `Tree` cancels a row press, a reorder
                drag and a single-click invoke at a right release, and already at the right press, as its specification
                asks; the menu popup ends a scroll thumb drag at either button's release, and a right release over a
                slider item invokes the stop under the pointer (read in the code, no menu suite run); every other
                control leaves a left gesture alone. Logged with it (`F4`).
          - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
            the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
            under the sanitizer.
        - [x] Built by a fourth worker and picked onto this branch on 23 December 2026, five commits (`0246295e9`,
          `98c7ae684`, `648857e4f`, `d9eb86f4c`, `dd5294d9c`: "Start no tab gesture on a tab that is hidden or gone
          once the press has run the application", "Do nothing at a release whose own capture message disabled or hid
          the control", "Ask nothing more of a host the control left while a tab closes or a drag loses its capture",
          "Read the tabs changed in a release's capture message, and count each reorder callback" (tests only), "Say
          that a tab press that can become a drag ends at a change of the tabs"); they apply with no conflict and
          change no public function. Read by the conductor in the worker's logs: on the code before, two tests stop on
          an out-of-range read, two fail by name, the sanitizer shows two reads of freed memory (in the press, and in a
          repaint's region), and clauses of the glide group fail. The worker split its commits after its proof build:
          no commit was built alone. `e9a243e83` formats the ring test and the gallery helper after them. The
          conductor's own run on `e9a243e83` in Debug on 23 December 2026, with three workers building, passes: the
          suites `NewControls`, `Control`, `Accessibility`, `Animation` and `Rendering` whole, and the embedded groups
          for the tab reorder glide, the control motion catalog, unseen motion and animation requests, each with exit 0
          and no failed line; the quick checks pass. OWED: Release and the sanitizer in the proof round.
          - Not made by the fourth worker: the host tests in the release and in the drop; the removal by identity when
            the same page goes during a cancel; the gesture that no capture carries.
          - Two differences an application can see that the texts do not say: after a press that starts no gesture the
            window host may still hold the capture until the release (one more capture message); and only an ANCESTOR
            disabled inside the drop's last request still drops (read, not tested).
          - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
            the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
            under the sanitizer.
        - [x] A second independent review by reading (23 December 2026, nothing built or run) said "integrate with
          follow-up": the three source commits do what their subjects say on both hosts; no regression was found in
          ordinary use (a click, a close, a drag, a right or middle button, touch and pen, reordering on and off, the
          scroll buttons); no capture is released twice or by the wrong owner. Its points, the third confirmed by the
          conductor in the code, with a fifth worker since 23 December 2026: Reconciled on 23 December 2026: every
          point of that review is ticked.
          - [x] Medium, new, a test: the close-button half of `TestTabControlPressReadsTheTabsAfterItsCapture` cannot
            fail (every release is on the first tab's body, and the capture is read after the release, which always
            frees it), and two cases of its tab half are covered up by the release's own guard. To build: assert before
            the release that no gesture exists; for the close button, undo the change and release over that tab's close
            button; one temporary fault per case. Corrected by the fifth worker: the test presses the control directly,
            reads the capture straight after the press, undoes the change and releases over the pressed tab; five
            temporary faults each fail it by name (below).
          - [x] Medium, older, on an embedded host only: a close-button press whose focus callback disables the control
            or its parent keeps its gesture while the embedded host drops the capture without telling the control; once
            the control is enabled again, a later release over that close button closes the tab with no press on it. A
            window is said to be safe (a stale capture is cancelled at the next message). To build: after the focus
            callbacks, end the gesture when the pressed tab has no place. Corrected by the fifth worker (below).
          - [x] Medium, older, in the HOSTS, which are not changed: a host destroyed inside the callback of an input it
            is itself dispatching still reads itself afterwards (the window host after the control's release handler;
            the embedded host's release path). The input specification says that this is not supported ("This does not
            extend to destroying the owning host during its own callback"), so the fragment's sentence on a host
            destroyed in a close callback is too strong: to reword. The control's own part is done (it asks nothing of
            a host it left). Reworded by the fifth worker in the fragment, and the input specification now says it as a
            rule: the application MUST keep a host alive until the input it is dispatching has returned, also when the
            control has moved to another host meanwhile. The hosts are not changed; whether to harden them is a
            decision logged in the plan of older faults (`F3` of `OlderFaultsFollowUp_2026-12-23.md`).
          - [x] Low, new: when the window that held the capture calls `ReleaseCapture()` in its own capture message,
            the control's new capture goes, no gesture starts and the click on a close button does nothing (before, the
            gesture started). To verify by a test on two windows, then to document. Verified by the fifth worker with a
            test on two windows and documented: that click does nothing, the next one acts, and the control does not
            take the capture a second time. The test records the behaviour; it was not seen failing.
          - [x] Low, a new gap: the release's guard runs before the drop's last request; an application that disables
            only the parent there still gets the drop (through a direct call to the control only). To build: the guard
            again after it, or the rule written down. Corrected by the fifth worker: the guard is repeated after the
            drop's last request (below).
          - [x] Low, older: a pointer move reads the control after a request that can end it (the drag's scroll speed);
            a selection tests the lifetime but not the host before it gives the focus. Both corrected by the fifth
            worker; the selection's host test is a guard only (the host already refuses the focus of a control outside
            its tree).
          - [x] Tests that are guards only (they pass without the correction): the close button's focus callback; the
            tabs read after the release's capture message. Not tested at all: the control moved to another live host
            while the press takes the capture; the control destroyed by the message of its own capture release; a focus
            callback that disables or hides; a second touch contact; an overflowing strip; a close through the host's
            own dispatch with the host destroyed. Added by the fifth worker and seen failing under a fault: an
            overflowing strip (close-button press only), the control destroyed by its own release message, a focus
            callback that disables or hides. The control moved to another live host fails only with every check off,
            and only for a tab that can be dragged; elsewhere it is a guard. Not done: a second touch contact during a
            press, logged in the plan of older faults (`F6`); a close through the host's own dispatch with the host
            destroyed (not supported, see above).
          - [x] Texts: "a change of the tabs ends it" is a little broad in the header, the guide and the fragment (a
            tooltip change and a selection change do not end a press; the specification's list is exact); the
            specification's "A press starts no gesture when…" omits a capture lost during the press. Corrected by the
            fifth worker: the header, the guide and the fragment give the specification's list and say that a new
            tooltip or a selection set by the application ends no press; the specification says the capture lost during
            the press.
        - [x] Built by a fifth worker and picked onto this branch on 23 December 2026, four commits (`dd59e1b50`,
          `1c089eb52`, `62cca9bf1`, `5c09cfdca`: "Make the tests of a tab press able to fail for what they name", "End
          a close-button press when the press's own focus callback makes the tab unreachable", "Test the control and
          its host again after the last request of a drop", "Say when a tab press ends, and which host an application
          may destroy in a callback"); they apply with no conflict and change no public function (one comment of the
          public header). The conductor read the whole change of the library's code (26 lines in the press, the move,
          the release and the selection), which is its review for this follow-up. Read by the conductor in the worker's
          logs: on the code before, the two close-press tests and the drop test fail by name and the sanitizer shows a
          read of freed memory in a drag's move (the scroll speed read after a request that destroyed the control); the
          five temporary faults of the press test fail by name and a sixth reads freed memory under the sanitizer. By
          the worker's logs its final runs pass: `NewControls`, `Control`, `Accessibility` and `Animation` in Debug,
          four embedded groups in Debug, `NewControls` and `Control` in Release, its six tests under the sanitizer. The
          conductor's own run on `bf76490eb` in Debug on 23 December 2026 passes: the suites `Tree`, `Animation`,
          `Control`, `NewControls`, `Accessibility`, `Grid`, `EditorControls` and `Rendering` whole, and the groups of
          the tree data paths, the reduced-motion gate, the page transitions, the control motion catalog, the unseen
          motion, the animation requests, the render effects and the tab reorder glide of the embedded program, each
          with no failed line. OWED: Release and the sanitizer in the proof round.
          - What an application can see: a close-button press whose focus callback disables or hides the control (or
            leaves its tab without a place) ends at once, and its window is told that the capture went; undoing the
            change before the release no longer closes the tab (on an embedded host a later release could close a tab
            that nobody pressed). A drop does nothing when its last request to the host disabled or hid the control or
            its parent. An application may destroy the control in the request a drag's move makes.
          - A new rule in the input specification, which states a limit that was already there ("This does not extend
            to destroying the owning host during its own callback"): the application MUST keep a dispatching host alive
            until its dispatch has returned. To tell the developer.
          - Rules the worker did not keep: its budget probably passed; its last commit was made while the embedded
            groups were still running; some calls chained a read-only git command with others.
          - [x] Paid by the final proof of the night of 23 to 24 December 2026 ("The final proof of this branch", under
            the checks owed): on `a0fe3fe6a` the nineteen suites that take no focus pass whole in Debug, in Release and
            under the sanitizer.
  - **Gate**: 0 allocations, 0 header layout builds and 0 `Measure`/`Arrange` calls per drag frame; a move frame
    repaints the strip band only and no pixel of the page; picture bytes 0 after landing; the layer path equals the
    main surface path within "Yes, allow 1 level"; 0 callbacks before the release; reduced motion lands drop and
    cancel at once; gallery captures mid-drag at frozen progress 0.5 in light, dark and High Contrast, left to right
    and right to left. **Kill**: if the layer path cannot meet the equality bound or shows a double shadow, slice 4 is
    dropped and the picture stays in the main surface.
  - **Needs**: `W5.5` for slice 2 (slice 4, which needs `W5.9`, is in the compositor plan). **Size**: L.

## Implementation record

A ticked item has its code, deterministic tests, contract text and changelog fragment. This table lists what a ticked
item still leaves open and where its implementation differs from its text.

| Item | Left open or different | Closes with |
| --- | --- | --- |
| `W0.10` | No way reaches `G6` (0 missed frames); the scroll rectangle comes later. | `D8`; its own plan |
| `W5.4` | Tests, pictures, four decisions. | `T1`-`T7`, `T35`, `T36`, `T38`, `T39`, `T44`; `D1`, `D2`, `D4`, `D11` |
| `W5.5` | Deferred tests; a look on screen; one decision. | `T8`-`T10`, `T37`, `T41`; `D3` |
| `W5.6` | The bytes of the snapshots. | the compositor plan |
| `W5.13` | Deferred tests; a few pixels not rigid in a scrolled panel. | `T11`, `T34`, `T40`; `F25` |
| `W10.1` | Private bytes vary by more than the 1% clause; no new `FX4` receipt. | `D12`, `D8`, `T42` |
| `W5.14` | Deferred tests; three decisions. | `T12`-`T22`; `D6`, `D7`, `D9` |
| `W5.15` | Deferred tests and one picture; a resting `Button` in light. | `T23`, `T24`, `T43`; `F18` |
| `W10.4` | Closed unbuilt, by the developer ("Yes, close it", 23 December 2026). | nothing |
| Tab drag picture | Deferred tests; one decision; the layer path. | `T25`-`T29`; `D10`; the compositor plan |
| Checks owed | Tests failing once under load; small work; small bounds. | `T30`-`T33`; `D5` |

Written at the final proof of the night of 23 to 24 December 2026. `T` and `D` name items of the
[plan of deferred tests](../WIP/MotionTestGapsFollowUp_2026-12-23.md), where a `D` is a decision the conductor took while the
developer was away and that waits for the developer's word; `F` names items of the
[plan of older faults](../WIP/OlderFaultsFollowUp_2026-12-23.md). `W5.12` and `W10.3` have no row: no deferred item and no
decision names them, and the limits their own rows state stay as stated. Two kinds of points that this plan held
outside its items are in those plans too since 24 December 2026: the read after a capture release, seen while this plan
was reconciled with the audit record (`F28`), and what earlier work kept as it is and never put to the developer
(`D13`). `D8` was answered by the developer on 24 December 2026 ("Build it later"): the scroll rectangle is built after
the merge, under its own plan, [ScrollRectangle_2026-12-24.md](../WIP/ScrollRectangle_2026-12-24.md).
