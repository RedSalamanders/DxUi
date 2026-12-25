# Suites owed on the merged code of performance and motion part 2, 25 December 2026

Status: ACTIVE — **to run first, at a time the developer names: nothing is built here, it is a proof to take.**
Created on 25 December 2026 on the developer's decision, in answer to "Run the focus-taking suites when the proof ends,
about 18:45?": "test will be later, if everything is done push and merge and move to done an keep a spec with all the
information to test". Part 2 was merged with the suites that take no focus proven on its final code, and with the
suites that take the keyboard focus, and two fixture suites run with them, proven on an older code only. This plan
holds everything needed to run them on the merged code: where, when, the commands, what each run must show, what
changed since their last run and what to do when one fails. A ticked item is run and its result recorded here; an
unticked item is not.

## What is proven and what is not

- **Proven on the merged code**: the nineteen suites that take no focus (`Foundation`, `Embedded`, `Grid`, `Theme`,
  `Control`, `MenuExitLifetime`, `NewControls`, `EditorControls`, `TextField`, `MultilineText`, `ReadOnly`, `ComboBox`,
  `Tree`, `Tooltip`, `Rendering`, `Animation`, `Accessibility`, `WindowHost`, `InteractiveLease`), whole, in Debug, in
  Release and under the sanitizer, with the closing checks. The record is the row "The final proof of this branch" of
  the [part 2 plan](../Done/PerformanceAndMotionPart2_2026-12-13.md).
- **Proven on an older code only**: the suites below. Their last whole pass is of 24 December 2026, between 04:24 and
  05:40, on the commits `a0ef04820` to `d6a03871d` of the part 2 branch, while the developer was away:
  - `Menu`: 142 tests, whole, in Release, under the sanitizer and in Debug (on `d6a03871d`).
  - `NativeTextInput`: whole, in Release, under the sanitizer and in Debug (on `a0ef04820`).
  - `MenuResources`, `MenuResourceScaling`, `MenuTextLayoutResources` and `Gallery`: in Debug (on `a0ef04820`).
  - Every run recorded 0 capability skips, and every desktop lease ended with "foreground unchanged, focus unchanged,
    pointer unchanged".
- **Never part of a part 2 round**: `ButtonContrast`, the seventh suite that `test.ps1` knows outside the nineteen. It
  needs no desktop lease and takes a few seconds; `R6` runs it so that every suite has run once on the merged code.

## What changed since their last run

Between `d6a03871d` and the merged code, 25 files under `src`, `include`, `Tests` and `Samples` changed. No file of the
menus changed, neither their code nor `Tests/Controls/DxUi.Tests.Menu.cpp`. What these suites run through and that did
change is shared code:

| Change | Where | Its fragment under `Changes/` |
| --- | --- | --- |
| A Debug build notes what each control draws, and reports and marks a control that paints outside its bounds | `src/Controls/DxUi.cpp`, `DxUi.Controls.cpp`, `DxUi.Internal.h`, `DxUi.WindowHost.cpp`, `src/Rendering/Embedded.cpp`, `include/DxUi/Diagnostics.h` | `2026-12-24-debug-paint-outside-bounds.md` |
| A control that joins a panel follows it at most four times, then is taken off every host | `src/Controls/DxUi.cpp` | `2026-12-23-host-change-stops-with-its-panel.md` |
| A `ComboBox` whose interaction state is reset lands at once | `src/Controls/DxUi.ComboBox.cpp` | `2026-12-24-combobox-reset-lands.md` |
| A `Tree` keeps its view still at a drop | `src/Controls/DxUi.Tree.cpp` | `2026-12-24-tree-drop-keeps-view.md` |
| A dragged tab's picture stops at its slot | `src/Controls/DxUi.Controls.cpp` | `2026-12-23-tab-drag-picture-travel.md` |

The first row is the reason to run them again: in a Debug build, and under the sanitizer, which is a Debug build too,
the noting runs in the paint of every control, for what it draws through the shared fill and stroke functions and for
the ink of its text. The test programs turn the mark itself off (`DxUi::Diagnostics::paintBoundsMark`), so no picture
of theirs can hold a mark; the noting and the message stay on. A Release build holds none of it.

## Before a run

- **Who decides when**: the developer. These suites take the foreground window, the keyboard focus and the pointer for
  the time of the run; nobody can type in another window meanwhile. `AGENTS.md` allows them only when the person at
  the desktop has agreed to the time. The answer of 25 December 2026 puts the run after the merge and names no time.
- **Never**: simulate input, move the pointer, force the foreground, change a system setting, or run them from a CI
  job or a session with no desktop (the run refuses: a locked screen, a disconnected session and a screen saver too).
- **Where**: a clean checkout of `main` at or after the merge of pull request 418, on the developer's desktop. Write
  down the commit (`git rev-parse --short=9 HEAD`) and the adapter the log names: on this machine the default adapter
  has changed across restarts (NVIDIA GeForce RTX 5080 or AMD Radeon), and the picture baselines of `Menu` were taken
  on it.
- **A quiet machine**: no build, no other test and no measurement at the same time. Tests that wait for a frame or
  for the UI Automation client fail under load and pass alone.
- **How it asks**: `./test.ps1 -Interactive` shows a dialog that says what will happen and for about how long; its
  default button is Cancel and it cancels itself after two minutes. With `-InteractiveAutoStart`, which needs the
  developer's explicit agreement to an automatic start, the dialog starts by itself after 30 seconds unless someone
  cancels. While the suites run a banner at the top of the screen says to keep hands off the keyboard and the mouse.
- **How long**: about 45 minutes for `R1` to `R6` once the three configurations are built. On 24 December 2026
  `Menu` alone took 24 minutes for its three configurations, and the rest of the batch 24 minutes with one Debug
  build. The dialog of each run says for about how long the desktop is taken; its estimate is about one and a half
  minutes for `R1` and for `R2` and about five and a half for `R3`, from timings older than today's `Menu` suite.

## The runs

Each command is one line, run from the root of the checkout, in PowerShell. `-SkipTooling` leaves out the tooling
tests, which `./validate.ps1` and the checks of a pull request run; drop it to run them too. Add
`-InteractiveAutoStart` to `R1`, `R2` and `R3` only under the agreement above.

- [ ] **R1 `Menu` and `NativeTextInput` in Release.**

  ```powershell
  ./test.ps1 -Configuration Release -Platform x64 -SkipTooling -Interactive -Suites Menu, NativeTextInput
  ```

- [ ] **R2 `Menu` and `NativeTextInput` under the sanitizer.**

  ```powershell
  ./test.ps1 -Configuration 'ASan Debug' -Platform x64 -SkipTooling -Interactive -Suites Menu, NativeTextInput
  ```

- [ ] **R3 `Menu`, `NativeTextInput` and the two menu resource fixtures in Debug.**

  ```powershell
  ./test.ps1 -Configuration Debug -Platform x64 -SkipTooling -Interactive -Suites Menu, NativeTextInput, MenuResources, MenuResourceScaling
  ```

- [ ] **R4 `MenuTextLayoutResources` in Debug.** It needs no desktop lease: `test.ps1` runs it without activation.

  ```powershell
  ./test.ps1 -Configuration Debug -Platform x64 -SkipTooling -Suites MenuTextLayoutResources
  ```

- [ ] **R5 `Gallery` in Debug.** It needs no desktop lease.

  ```powershell
  ./test.ps1 -Configuration Debug -Platform x64 -SkipTooling -Suites Gallery
  ```

- [ ] **R6 `ButtonContrast` in Debug.** It needs no desktop lease.

  ```powershell
  ./test.ps1 -Configuration Debug -Platform x64 -SkipTooling -Suites ButtonContrast
  ```

## What each run must show

- `test.ps1` ends without throwing and prints `All N requested suites passed.`
- One line `PASS <Suite> (0 capability skips recorded)` for each suite. An interactive run that records a skip fails:
  it exists to execute what the other runs skip.
- For `R1`, `R2` and `R3`: `Foreground lease (completed): foreground unchanged, focus unchanged, pointer unchanged`.
- For `R2`: `PASS AddressSanitizer detection probe (isolated expected failure)` and no other sanitizer report.
- `Menu` runs 142 tests; a different count means that a test was added or removed since, to explain before the tick.
- The whole output of a suite is in `.build/evidence/test-runs/<run>/payload/logs/`, in the file
  `test-<Suite>-x64-<Configuration>.interactive.log` for a run under the lease. A failed check is a line `FAILED:`,
  followed by `FAILED in test: <name>`; a test that outlives its 300 seconds writes `TIMEOUT:` and the program exits
  with 124. The lease's own exit codes: 20 no desktop, 21 declined, 22 busy, 23 no warning shown, 24 the launch
  failed, 25 the desktop was not restored, 26 interrupted, 27 the result could not be written.

## When a run fails

- Run the failed test again alone, on a quiet machine, before calling it a fault:

  ```powershell
  ./test.ps1 -Configuration <configuration> -Platform x64 -SkipTooling -SkipBuild -Interactive -Suites Menu -Tests <name>
  ```

- Two tests of `Menu` failed on 24 December 2026 and were corrected in the tests, not in the library; both came from
  the fade of a menu row's highlight, and both are the first to look at:
  - `TestMenuPopupAcrylicLightVisualBaseline` compared a picture taken during the fade ("acrylic light menu popup
    baseline matches", a difference ratio of 0.21). Corrected in `ccb5cec1d`.
  - `TestContextMenuPopupFrameCreditSeamRendersEachKeyStepAtOnce` counted the fade's paint ("key step 0 renders the
    popup once within its pump (2 paints, 0 deferred)"), in Debug and in Release. Corrected in `d6a03871d`.
- A picture test that fails on the other adapter than the one of its baseline is not a fault of the library: say
  which adapter the log names.
- A fault of the library is corrected on a new branch from `main`, in its own pull request, with its test; the part 2
  branch is merged and takes no further commit. A fault that is not corrected at once becomes an item of the
  [plan of older faults](OlderFaultsFollowUp_2026-12-23.md).
- Record under the run's item: the commit, the date, the adapter, the counts, and for a failure the line `FAILED:` and
  what was done about it.

## Not in this plan

- The tests that part 2 deferred because no user of an application meets them, and the gaps the paint message and the
  attach correction leave: the [plan of deferred tests](MotionTestGapsFollowUp_2026-12-23.md) (`T1` to `T53`, and the
  records under `D5`) and `F31` of the plan of older faults.
- The measurements that show a window on screen: each needs the developer's yes before it starts, and none is owed
  for the merge. `./performance-scroll.ps1` belongs to the [scroll rectangle plan](ScrollRectangle_2026-12-24.md); the
  menu receipt of the fixture `FX4` is `T42` of the plan of deferred tests.
