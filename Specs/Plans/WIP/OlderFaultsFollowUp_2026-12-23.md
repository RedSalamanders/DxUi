# Older faults found while reviewing performance and motion part 2, 23 December 2026

Status: ACTIVE — **to run after performance and motion part 2 is merged, after the audit simplifications.** Created
on 23 December 2026 on the developer's decision ("Yes, follow-up plan", in answer to "Should older faults that reviews
find, present on main too, go to a follow-up plan?"). The independent reviews of the part 2 branch found faults that
this branch did not introduce: they are on `main` too. Correcting each on the branch kept moving its close, and each
correction changed behaviour for every application. They are logged here instead, with what is known of each, so that
none is lost. None is started, except `F1`, which is built on a branch of its own and held. A ticked item is
implemented; an unticked item is not.

- **What stays on the part 2 branch**: every fault that branch introduced, and everything the developer decided for
  it. A review finding marked "new" in the part 2 plan is not moved here.
- **Priority and start**: medium, below the [audit simplifications](AuditSimplifications_2026-12-22.md), which the
  developer named the next plan to run; the order between the two is the conductor's proposal and the developer's to
  change. This plan is committed on the part 2 branch so that it merges with that code. No item starts on a `main` that
  lacks that branch: `F1` and `F2` are written against its code.
- **Rule for every item**: a fault is first shown by a test that fails on the unchanged code (kept as a log), then
  corrected; a correction that changes what an application sees gets an independent review before it is called done;
  the suites it touches pass in Debug, in Release and under the sanitizer.
- **Owning contracts**: [input and accessibility](../../UI/UI_InputAndAccessibility.md),
  [controls and layout](../../UI/UI_ControlsAndLayout.md) and [validation](../../Testing/Testing_Validation.md).
- **Coordinated plans**: [performance and motion, part 2](../Done/PerformanceAndMotionPart2_2026-12-13.md), which records
  where each item was found and what was read; [audit simplifications](AuditSimplifications_2026-12-22.md);
  [remaining work](RemainingWork_2026-11-04.md), the general ledger.
- **Where the text comes from**: the reviews by reading of 23 December 2026 and the workers' reports of that day, as
  the part 2 plan records them. A point said "read" was read in the code by a reviewer and not reproduced; the
  conductor has not verified the points of `F1` in the code. Line numbers have moved since: this plan names files,
  types and functions only.

## Order of work

`F1` first: it is the one a user sees, and it is already built. `F2` next (reads of freed memory, each reached only
when an application destroys a host or moves a control inside a callback). `F3`, `F4` and `F7` wait for a decision.
`F5` and `F8` are verified before anything is changed. `F6` is a test. `F9` goes with `F2`: one line and its test.
`F10` to `F19` came from the reconciliation of the part 2 plan on 23 December 2026, which still listed them as open:
`F10` is the one a user pays for at every focus move; `F18` waits for a decision; the others are low. `F20` to `F24`
came from the last night of the part 2 branch (23 to 24 December 2026): `F20` and `F21` are verified first; `F22` goes
with `F2`; `F23` and `F24` are colours a user sees, in one theme each. `F25` came from the close of that branch: a few
pixels at three scales, to explain first. `F26` to `F32` came from the audit remediation record when it was archived
with part 2, and from the review made that day of its second attach correction: `F26` and `F28` wait for a decision,
`F27` needs a design, `F29` goes with `F2`, `F31` was corrected on that branch, `F30` and `F32` are verified first.
`F33` and `F34` came from the developer's answer on the `Tree`'s view at a drop (24 December 2026): `F33` waits for a
decision, `F34` is what that change left, `F35` is a look its review found. `F36` came from the closing checks of that
branch (25 December 2026): a probe that no script builds.

## Items

- [ ] **F1 A control keeps its hover when a click ends under a pointer that has not moved.** Medium.
  - **Today, on `main` too, since the first import**: after a click on a window, the clicked control stops looking
    hovered until the pointer next moves. The window host releases its own mouse capture at the button's release, and
    its handler of the capture change ends the hover whatever took the capture; nothing hovers the control again
    before the next move. In High Contrast the look now drops in one frame instead of fading. An embedded host gets no
    such message and keeps the hover. No text says it is intended.
  - **Built and held**: one commit, "Keep a control hovered when a click ends under a pointer that has not moved", on
    the local branch `pm2/high-contrast-colors-land-3` (`0147bc453`; eight files; fragment
    `Changes/2026-12-23-hover-kept-after-click.md`). It is NOT on the part 2 branch. `ReleaseMouseCapture` marks the
    capture message it causes itself; the handler then resolves the hover again at the pointer's place when no mouse
    button is down, the mouse was last inside the client area, no contact is pressed or hovering and no reset runs.
    The motion catalog's press rows then expect exactly their landings at a release on both hosts. By the worker's
    logs its two new window tests fail by name on the code before, and ten suites pass in Debug with it.
  - **Its independent review (by reading, nothing built or run) said "integrate with follow-up"**: the mark cannot
    go stale, no real input state is read, the host, the window and the controls are tested again after each call
    that can run the application, and the catalog is not weaker. To do before it lands:
    - [ ] Medium: a hover change that the leaving control's own callback interrupts counts as done. Press on A,
      release over B; A's hover callback changes a visibility, bounds or the tree; the hover update returns early with
      A still recorded as hovered and the handler skips its cleanup: A gets no mouse-leave, B is not hovered, and the
      next move tells A a second time that its hover ended. Before the commit the hover ended completely. To build:
      the hover update reports whether it completed; on an interruption with the same live host, resolve once more
      or finish the leave.
    - [ ] Medium, read and not reproduced: a touch tap that reaches the host as promoted mouse messages (an
      application whose window procedure does not forward the pointer messages) can leave the control hovered after
      the finger lifts. To build: a mouse message whose extra information names touch or pen counts as away.
    - [ ] Medium, a test: the test of a capture taken by another window keeps the button down in its three cases, so
      the conditions "the host's own release" and "no other window" could be dropped and it would still pass. To add:
      a capture lost to another window after the button is up.
    - [ ] Low: the `Tree`'s hovered row stays where a reorder drag began until a move, and the `Grid`'s hovered
      column after a header reorder or a column resize (the leave at the release used to clear them): clear the row
      or column hover when the drag starts, as the `TabControl` does. A `TabControl` close button: a removal does
      not adjust the hovered tab, so the tab that takes the index looks hovered: resolve the hover again after the
      removal. A `Button` that its click moves stays hovered away from the pointer; one whose click opens a
      drop-down or a modal dialog keeps its hover until Windows reports the leave. Suspected only: a release over a
      child window that covers the client area.
    - [ ] Low, its texts: the hover ends "on `WM_CANCELMODE`" is false without a capture; "when a touch or pen
      contact lifts" is false for the promoted tap; the fragment's "hovered at once, without waiting for a move" is
      false for a `ScrollPanel`'s child, a row or a tab, and "stays hovered while the pointer is still on it" is too
      strong.
    - [ ] Tests: in the worker's log on the code before, a third failing line comes from a check that the final test
      no longer holds, so no log shows the added touch check passing before the change; two of the new tests pass on
      the code before (guards). Not tested: the window destroyed in a callback, the leave tracking armed again, the
      right button, a `ScrollPanel`'s children.
  - **Gate**: the review's three medium points corrected and seen failing first; `WindowHost`, `Animation`, `Control`,
    `NewControls`, `Accessibility`, `Grid`, `Tree` and the control motion catalog pass in the three configurations; a
    second review of the finished change.

- [ ] **F2 Host changes: the exposures older than part 2.** Medium to low.
  - **Context**: part 2 made a control's change of host survive an application that destroys a host, or moves the
    control again, while the change runs (`Detail::HostChange`, `Detail::ReleaseHostChanges`). Before it these
    sequences read freed memory. The reviews named places of the same kind that part 2 did not reach; each needs a
    host destroyed, or a control moved, inside a callback, which the hosting guide tells an application not to do.
  - [ ] `ControlHost::SetRoot` is not protected when the host is destroyed while the new root joins.
  - [ ] The library's overrides of the host change that read the control after their base call: `ColorPicker`,
    `ProgressBar`, and the sites of `TagPicker`, `MenuBar`, `ComboBox`, `TextField`, `Grid` and `Tree` that release a
    motion at the next tick (verified by reading by a review).
  - [ ] `ScrollPanel::ApplyScrollMotion` reads its extent after a repaint request and before its lifetime check.
  - [ ] `Panel::ClearChildren`: a child it holds that the detach callback of ANOTHER child deletes is read
    afterwards, with or without a destroyed host (read by the last worker of the host changes; a child deleted by
    its own detach is covered by part 2).
  - [ ] Not read at all for the same exposure: the retired root of the active paint tree, the popups' and the menus'
    contents.
  - [ ] Every test of a host change is on the embedded host: one on a native window host.
  - **Gate**: each point shown by a test under the sanitizer before its correction, or reported as read only with
    the reason no test can show it; no cost added to a paint, a tick, a layout pass or an ordinary add or removal.
  - **Also here** (from the part 2 plan, 23 December 2026): the library overrides that use the control after their base
    attach or detach ran application code (`ColorPicker`, `MenuBar`, `ProgressBar`, and the sites of `ComboBox`,
    `TextField`, `TagPicker`, `Grid`, `Tree` and `MenuBar` that release a motion at the next tick without a lifetime
    test); verified by a review by reading, not started.

- [ ] **F3 A host destroyed inside the callback of an input it is dispatching.** Low. DECISION.
  - **Today**: the host reads itself after the control returns (the window host after the control's release handler;
    the embedded host's release path). The input specification says so as a rule since part 2: the application MUST
    keep a dispatching host alive until its dispatch has returned, also when the control has moved to another host
    meanwhile.
  - **To decide**: keep the rule (nothing to build), or make each host test its own life after every callback of a
    dispatch. The second touches every input path of both hosts and needs its own design.

- [ ] **F4 The right button during a left-button gesture, outside the `TabControl` and the `Grid`'s release.** Low.
  DECISION.
  - **Today**: the developer decided on 23 December 2026 that a `Grid` gesture ignores a right-button release, as the
    `TabControl` does. Read by that work, nothing changed: a right PRESS over a `Grid` row during a left drag still
    selects that row and asks for its context menu, and a real menu takes the capture and so ends the drag (the
    `TabControl` ignores that press); the `Tree` cancels a row press, a reorder drag and a single-click invoke at a
    right press and at a right release, as its specification asks; the menu popup ends a scroll thumb drag at either
    button's release, and a right release over a slider item invokes the stop under the pointer (read in the code, no
    menu suite run).
  - **To decide**: one rule for every control (a left gesture ends at the left release only, and a right press
    during it does nothing), or each control as it is.

- [ ] **F5 The `Grid`'s indeterminate marquee in right-to-left.** Low. To verify first.
  - **Seen by reading, not tested**: the marquee's fill is pinned to the right edge of its track in right-to-left, so
    its band may change width instead of travelling.
  - **First step**: a capture of the marquee at three phases in right-to-left; only then a correction.

- [ ] **F6 A second touch contact during a tab press.** Low. A test.
  - No test presses a tab with one finger and lands a second contact before the release; the reviews of the tab
    gestures named it as not reached.

- [ ] **F7 Colours of a High Contrast theme that are not system colours.** Medium. DECISION.
  - **Today**: the developer decided on 23 December 2026 that a hovered `TextField` or `ComboBox` in High Contrast
    takes whole colours only, and part 2 builds that for the field's own fill and outlines. The worker that built it
    listed, by reading `src/Controls/DxUi.Theme.cpp` and not in pictures, what else a High Contrast theme shows that
    is a mix; nothing of it was changed:
    - the palette `MakeThemePalette` builds: the surface, the header, `border`, `gridLine`, `borderDefault`,
      `borderStrong`, `subduedText`, `disabledText`, `buttonFill`, `inputFill`, `inputBorder`, `buttonBorder`,
      `buttonHotFill`, `buttonPressedFill`, `headerHovered`, `headerPressed`, the tooltip background and
      `focusStroke` are derived (in the gallery's black theme `inputFill` is about (0.06, 0.07, 0.08), not black);
      `hoverFill` and `pressedFill` are the focus stroke at 30% and 38% opacity;
    - every disabled look (`TextField`, `ComboBox`, `Button`, `Toggle`, `Checkbox`, `RadioButton`, `ColorSwatch`):
      the window colour mixed with the part's own, from 42% to 78%;
    - hover and press outside the two fields: the `Button`'s border (16 to 24%), the `Toggle`'s row fill, the
      `Checkbox`'s and the `RadioButton`'s backplate, the `ColorSwatch`'s fill and border; inside a `TextField`, the
      clear and the reveal buttons under the pointer (the translucent hover and press fills over the field's fill,
      found by the review of the hovered fields);
    - looks at rest: the `Toggle`'s track, its border and its knob border, the checked `Checkbox`'s and
      `RadioButton`'s border, the `ColorSwatch`'s sample border, the `ProgressBar`'s track, the toolbar separator,
      the tooltip border, the `Grid`'s group fill, progress track and swatch border, the list icon, a `ComboBox`
      Window button's border while its list is open;
    - seen by a text search and not followed: the button chevron, the `Slider`'s thumb chrome and disabled fill, the
      `TagPicker`'s remove mark, two places of the editor controls, the `Grid`'s alternate and hovered rows, the
      menu and popup materials.
  - **To decide**: whether a High Contrast palette holds system colours only (it changes the look of every control in
    High Contrast, and each state then needs a whole colour that still tells it from the others), or only named
    states are made pure, or the derived colours stay.
  - **First step, whatever is decided**: the gallery's High Contrast sheets read colour by colour, so that the list
    above is checked in pictures.
  - **Also here** (from the part 2 plan, 23 December 2026): the `Slider` touch halo has no test from pixels (the rule
    is tested where the colour is resolved); in the gallery the rich text view's search highlight outline stays in the
    selection fill.

- [ ] **F8 A disabled `ComboBox` under the pointer shows its hover fill.** Low. To verify first.
  - **Read by the review of the hovered fields, not reproduced**: `ResolveComboBoxVisualStyle` gives a disabled
    Modern box the hot fill of its drop button while the pointer is over it, in every theme.
  - **The Window box too** (read by the worker of the hovered fields' follow-up on 23 December 2026, and by the
    conductor in the code): a disabled Window box that is marked hovered takes the palette's hot fill for its drop
    button, in High Contrast as well, where that fill is a mix. The test
    `TestHighContrastHoveredFieldAgainstFocusedOne` records this as it is: a correction changes that clause. Not
    checked: whether a host ever marks a disabled box as hovered.
  - **First step**: a test on the resolved style, then a capture; only then a correction.

- [ ] **F9 A `TabControl` destroyed inside its own page's paint is read afterwards.** Low. With `F2`.
  - **Today, on `main` too**: `TabControl::Paint` paints the page, then the header divider (`PaintHeaderDivider`),
    which reads the control. A page control whose own `Paint` destroys the whole `TabControl` (it removes the strip
    from its parent) leaves a read of freed memory there, with or without a drag. Shown by a worker of the lifted tab
    picture on 23 December 2026 under the sanitizer (the read is in `GetBounds`, under `GetContentRect`,
    `GetHeaderDividerRect` and `PaintHeaderDivider`).
  - **Correction**: the part 2 branch added a lifetime test after the divider, for the lifted picture; move it before
    the divider, and return there when the control is gone. One line.
  - **Test**: a page control whose `Paint` removes the strip from its parent in the middle of a frame, on an embedded
    view, under the sanitizer; fails before, passes after. The worker wrote it and took it out because it cannot pass
    before the correction (`TestTabLiftedPicturePagePaintRemovesTheStrip` in its notes); write it again from this
    description.
  - **To check first**: what else of a container reads itself after its children are painted (the `Panel`'s own paint
    survived in the worker's run; other containers are not read).

- [ ] **F10 A focus move or a hover change of the host repaints the whole view.** Medium.
  - **Today, on `main` too**: `ControlHost::SetFocusControl` ends with an invalidation that names no control, on a
    window host too, with or without a focus ring fade: every Tab key press or click that moves the focus is a whole
    frame (seen on a window host: 1 present, none partial, a far control painted). The host's own hover change
    (`PaintExtentAccess::AddHoverChange`) repaints the whole control the pointer enters or leaves (seen on a `Tree`).
  - **First step**: find what else draws from the focus (a selection shown as inactive, a default button, a container
    that shows the focus inside it), then name the two controls in the invalidation. Two tests of the part 2 branch
    leave the focus fade out for this reason.

- [ ] **F11 A `ComboBox` popup's change that lands repaints the whole view.** Low.
  - **Today, as before part 2**: a highlight change that lands (reduced motion, High Contrast, a blurred material)
    repaints the whole view, where one that fades repaints the popup alone. A narrower repaint was tried and taken
    back: it made `TestAttachedComboBoxPopupMouseLeaveRestoresKeyboardHighlightedItem` fail (a popup never painted; the
    cause was not found).
  - **First step**: find that cause.

- [ ] **F12 A Ctrl+click on a `Tree` with multiple selection copies the whole selection.** Low.
  - **Today, older than the selection fade**: the toggle collects every visible row's id and copies the selection
    several times: 57 allocations of about 3.46 MB for 100,000 selected rows (13 in Release), measured by a worker of
    part 2.
  - **First step**: a test that counts the allocations of one toggle, then the correction.

- [ ] **F13 A `Grid`'s held want asks a wake that is already past.** Low.
  - **Read, not shown by a test**: in `Grid::AdvanceRowAvailability`, a held want whose scroll offset no longer matches
    asks a wake already past until the next paint. A test needs a fast scroll fixture.

- [ ] **F14 UI Automation raises no bounds-changed event for rich elements.** Low.
  - **Today, older than part 2**: a move of a `RichTextEditor` by a transform or a scroll raises the event for the
    control's own fragment and the password reveal button only, not for its semantic and annotation elements: a client
    that keeps their rectangles is not told (they are right when asked).

- [ ] **F15 The `Grid`'s pending and failed texts publish nothing when they change.** Low.
  - **Read in the code, not tested**: `Grid::SetPendingStateText` and `SetFailedStateText` store their text and publish
    nothing, so a text changed while pending or failed rows are shown keeps the old accessible name until something
    else publishes. The `Tree`'s setters are alike.
  - **To decide first**: correct it, or state as the contract that the texts are set before rows are shown.

- [ ] **F16 Tests that a resting pointer can disturb.** Low. Tests.
  - **Not established**: `TestAttachedComboBoxSentMouseHoverAndOutsideDismiss` (suite `ComboBox`) shows its window at
    120, 120 on the screen and requires the hovered list row after a move it delivers itself; a pointer resting inside
    that rectangle may receive a real move when the host releases the capture. Not assessed: the tests of the
    focus-taking `Menu` suite one by one, the `InteractiveLease` tests, and menus opened indirectly (a `MenuBar` opened
    by a key).

- [ ] **F17 `PageHost::SetPage` decides once whether it animates.** Low.
  - **Today, older, and one callback wider with part 2**: the application code that `SetPage` runs afterwards (a
    detach, a focus callback, the early landing that part 2 added) can turn the theme to `Remove`; a transition then
    starts, asks one tick and is landed by it.
  - **Correction**: read the form again after that code.

- [ ] **F18 A resting `Button` cannot be told from its card in the light theme.** Low. A design decision.
  - **Seen in the gallery's pictures, not new**: in the light theme a standard `Button` at rest has no fill or border
    that the eye tells from the card under it (the tile `Button / Standard`).

- [ ] **F19 The `MenuBar` activates at Space and Enter while Alt is held.** Low.
  - **Today, on `main` too**: `MenuBar::OnKeyDown` ignores the modifiers. Part 2 corrected the same gap in the
    `Button`, the `Toggle` and the `Expander` (the system keeps Alt+Space and Alt+F4).
  - **Proof**: its keys belong to the menu suites, which take the keyboard focus: the developer's agreement is needed
    to run them.

- [ ] **F20 A control whose override keeps an ordinary detach names its host after the host's end.** Low. To verify
  first.
  - **By reading, on `main` too**: `ControlHost::Detach` and a host's end reach a control through the virtual
    `PropagateHost`; an override that does not pass a "no host" on leaves the control naming the freed host, and its
    destructor reads it. Part 2 takes such a control off only where a host is destroyed while a host change of that
    subtree is running (`Detail::ReleaseHostChanges`). The upgrade guide asks to pass the call on each time.
  - **Correction**: the host's own detach takes the tree off past overrides, as the release of a running change does;
    or a diagnostics check that names the override.

- [ ] **F21 A drag goes on with no button held once its capture is gone, in six controls.** Low. To verify first.
  - **By reading, unchanged by part 2**: after `ControlHost::ReleaseMouseCapture`, or after a lost left release
    followed by another button's release where the control ignores the other buttons (the `Slider` does), pointer moves
    with no button held continue the drag of the `Slider`, the `Splitter`, the `ColorPicker`, a `TextField`'s
    selection, the `Tree`'s row drag and thumb, and a `RichTextEditor`'s selection (its scrollbar stops but keeps its
    gesture). Part 2 corrected the `TabControl` and the `Grid`, where a gesture now ends as a lost capture ends it; a
    `ScrollPanel`'s thumb already ended at the next move.
  - **Correction**: the same rule in each, or the host telling the captured control when the application releases the
    capture.

- [ ] **F22 A `Grid` destroyed inside a request of its own pointer handler is read afterwards.** Low. With `F2`.
  - **By reading, on `main` too**: on an idle embedded host a request reaches the application at once, and the
    application may destroy the `Grid` there. Part 2 corrected the end of a gesture without its left release
    (`Grid::OnCaptureLost`, `Grid::ApplyScrollMotion`). The same shape remains where a handler is called directly on
    such a host: the left release of `Grid::OnMouseUp` (after `SyncScrollbarAnimation` a thumb drag reads its scroll
    offsets, after `Invalidate` a header reorder and a header press read the columns and the sort; this is the ordinary
    end of a thumb drag, to take first), a thumb drag's move in `Grid::OnMouseMove` (`InvalidateScrollbar` after
    `SyncScrollbarAnimation`) and `Grid::OnMouseDown` (the `switch` after `SyncScrollbarAnimation`). Not established:
    whether a request can happen after `FinishScrollPan` returns a tap.
  - **Proof**: the cases of `--test-landing-drops gesture` show the form of the test (an idle embedded view whose
    application destroys the `Grid` in the first request, read under the sanitizer).

- [ ] **F23 In rainbow dark a `ComboBox` list's selected row is black text on a dark fill.** Low.
  - **Seen in the gallery's pictures and read, on `main` too**: in rainbow mode `ResolveComboBoxVisualStyle`
    (`src/Controls/DxUi.Theme.cpp`) makes the fill of the selected row that is not the highlighted one from the accent
    hover colour at 30% in a dark theme, and chooses its text with `ChooseContrastingTextColor`, which judges the
    colour without its alpha: it finds a light blue and answers black, while the painted fill is that blue at 30% over
    the dark list. The highlighted row's text is chosen the same way, at 86%. Nothing was built or measured.
  - **Correction**: lay the fill over the list's own fill before choosing the text colour, as the `Grid`'s rainbow rows
    do.

- [ ] **F24 In a selected row of a `Grid` without the focus a badge is dark blue on black.** Low.
  - **Seen in the gallery's pictures (`Grid / Cell variants`, Light) and read, on `main` too**: for a selected row
    `ResolveGridBadgeVisualStyle` drops the badge's tone and swaps the row's colours (the pill takes the row's text
    colour, its text the row's fill). Without the focus the row's fill is the inactive selection colour, which is
    translucent, and the row's text is black: the pill is black and its text is that translucent blue over black, about
    2 to 1 by a reader's arithmetic. With the focus the pill is white with opaque blue text (by reading). Part 2 added
    a mix of the two looks while a selection fades; by reading it leaves the look at rest as it was.
  - **Correction**: give the badge's text the row's fill laid over its surface, or keep the tone's own colours where
    they reach the contrast.

- [ ] **F25 Inside a scrolled panel a `Toggle`'s stroke and two `TabControl` pixels do not move rigidly at 125, 150 and
  175%.** Low. To explain first.
  - **Measured by a test of part 2, older than it**: part 2 draws a `ScrollPanel`'s content on whole device pixels, and
    its test `TestEmbeddedScrollPanelRigidScroll` compares every scroll offset with the content moved rigidly. On
    `main` 58 cases failed (111 of 131 offsets differed at 125%, 117 at 150%, 130 at 175%). With part 2 none differs at
    100%; at the other scales only colour emoji (at most 4 levels) and this rest differ: the `Toggle`'s stroke (3
    pixels by 8 levels at 125%, 4 by 20 at 150%, 7 by 16 at 175%) and two pixels of the `TabControl` at 150%. The test
    names them as a known rest. Not explained and not looked for: which draw of each control lands off the device
    pixels under a moved ancestor.
  - **Correction**: find the draw, snap it as the other strokes are snapped, and take the two names out of the test's
    known rest.

- [ ] **F26 In the Subtle style a code block that is the first content of a page or of a column has no top edge.** Low.
  DECISION.
  - **Seen, on `main` too** (a temporary probe of 22 December 2026, not committed; from the audit remediation record):
    as the first content of a page the block's top edge is not drawn (the only strokes of its column are at its
    bottom), while with a paragraph before it the top edge is there. By reading, the strip above its first line belongs
    to no span and is clipped, so its language label and the top of its fill would not be drawn either. The code frame
    is not in the bands: the cause of the page flow fault that part 2 corrected for a width change.
  - **To decide**: correcting it can move page breaks. It needs a pixel test first.

- [ ] **F27 A hide, a show and a redraw block made inside one frame's paint still release the window's resources.**
  Low. Needs its own design.
  - **Measured, the same before and after part 2 corrected the stale hidden release, and stated in the Win32 host
    specification**: the release waits for the frame's end, so the show has no request to clear; clearing it there
    would also drop the whole-frame repaint it drives.
  - **Kept beside it**: a child window shown under an already hidden parent gets no `SWP_SHOWWINDOW`, so its request
    stays; it is really unseen at the message, so that release is defensible.

- [ ] **F28 A control that releases the pointer capture and then reads itself.** Low. DECISION.
  - **By reading, old and general** (seen on 22 December 2026 while the part 2 plan was reconciled with the audit
    remediation record): the glide back of `TabControl::CancelTabReorderDrag` reads the control after releasing the
    pointer capture, with no lifetime check between, and every control that releases a capture and then reads itself
    has that shape. On an embedded host the release reaches the embedding window's procedure (`WM_CAPTURECHANGED`),
    which is the application's: one that destroys the control there would be read after it. The reach is very narrow.
  - **To decide**: a rule in the input specification, as for `F3` (the application does not destroy a control inside
    the capture change that the control caused), or a lifetime check after every release.

- [ ] **F29 Two attach cases that the corrections of part 2 left.** Low. With `F2`.
  - **From the review of the attach corrections (22 December 2026)**: a page given to a `PageHost` that dies in the
    attach is destroyed without being told it left the host; a parent moved to another host inside the child's own
    density callback does not announce that host's density again to the child.
  - **Proof**: the cases of `--test-attach-parent-destroyed all` show the form of the test.

- [ ] **F30 The panel glide's repaint requests are not declared to UI Automation.** Low. To assess first.
  - **Stated by a worker on 21 December 2026, as before part 2, and not assessed**: the audit remediation record says
    no more. What a declaration would change here for an assistive tool is not established.

- [x] **F31 A child that is joining can end on a host its panel has left, when the panel's next host is destroyed
  meanwhile.** Low. With `F2`.
  - **From an independent review of the second attach correction (24 December 2026, by reading; the conductor read the
    loop named here and not the rest)**: in `Control::ReparentWithPreviousInheritance` the loop that makes a joining
    control follow its parent's host ends when a call leaves the control on the host it had, which it takes for an
    override that keeps the control where it is. A move that was cut short looks the same: the application moves the
    panel to a second host inside the child's attach, then, before the child has reached it, takes the panel out and
    destroys that second host (in the child's `CancelVisualContentPreparation` override, or in a further request of the
    first host). The child stays on the first host, its panel on none, and `AddChild` returns it. Destroying the first
    host later does not reach the child, which then reads it.
  - **Older, narrowed by part 2 and not closed**: before part 2 such a child never followed its panel at all. The loop
    also has no bound for an application that moves the panel at every host change; `PageHost::AttachPagesWhole` stops
    at two passes for that reason.
  - **What it contradicts**: the embedded hosting specification's sentence that the attach ends with the control on the
    host its parent then stands on, and the changelog's "what outlives it is on no window or view". Both need a host
    destroyed inside a callback, which the same paragraph of the specification excludes.
  - **Correction**: end the loop only when the parent's host is unchanged since the call too, and bound its passes; a
    test in the form of `--test-attach-parent-destroyed all`.
  - **Decided by the developer on 25 December 2026** ("Correct it now", to "Correct the older fault F31 (a view
    destroyed inside a callback) after the merge?"): corrected on the part 2 branch, before its merge, and not with
    `F2`, whose other points stay for after it. The other choice put was to leave it here until then.
  - **Corrected on 25 December 2026** in `01061f458`, `f5771596d` and `1dfd76d3f`, and ticked the same day, after the
    final proof of the part 2 branch passed on that code (the nineteen suites that take no focus, in Debug, in Release
    and under the sanitizer, the whole `Embedded` suite among them; the part 2 plan has the record). The loop that
    makes a joining control follow its parent no longer ends when a call leaves the control on the host it had. The
    control follows at most four times in one attach. A control that is then still not on its parent's host is taken
    off whatever host it is on, past an override that keeps it there or sends it to another one, and after each follow
    whatever is below it on a host that its own container is not on is taken off the same way. All of it runs inside
    the loop, which an ordinary attach does not enter: an ordinary add gains one local integer.
  - **Shown before the correction, under the sanitizer**: the parent's next host destroyed in the child's cancellation
    or in a request of the first host (heap-use-after-free in `ControlHost::IsCaretOwner`); a control whose override
    keeps every "no host", and one below the control that joins (heap-use-after-free in `~Control`); a control whose
    override sends "no host" to a third host; three forms of a panel moved at every change, which only the test's cap
    of 100 moves ended. Eleven cases of `--test-attach-parent-destroyed`. Four mutations (the old ending back, no step
    past the override, no sweep below, no take-off at the bound) each fail the cases written for them: 10, 1, 1 and 7
    of the eleven.
  - **What an application sees** (the fragment `2026-12-23-host-change-stops-with-its-panel.md`,
    `Rendering_EmbeddedD3D11.md`, `UI_ControlsAndLayout.md`, `docs/upgrade.md`): where its code goes on moving the
    panel, the control ends on no host while its panel may be on one, and `PageHost::SetPage` refuses such a page; a
    `PropagateHost` override that keeps a joining control from its panel's host, or puts it on another one, is called
    up to four times more, and the control ends on no host (before, one put on another host stayed there). The
    specification's sentence "the attach ends with the control on the host its parent then stands on" is qualified for
    these endings.
  - **Reviewed independently by reading** after the first commit: no High fault; the second commit answers what it
    asked (the third host, the control below, three imprecise texts, four missing cases), and the conductor read both
    source changes. **Left open**: application code that calls the control's own `PropagateHost` while the library
    takes it off decides where the control stays (the specification names it as the one exception; found by reading, no
    test); the same override in a tree that leaves its host with no attach running, an ordinary `TakeChild`, is not
    covered and stays with `F2`; no case has a control below that sends "no host" to a third host, nor a next host
    recreated at the same address.
  - **The worker's runs**: the three builds without a warning; `--test-attach-parent-destroyed all` exit 0 in Debug, in
    Release and under the sanitizer; the Debug suites `Embedded`, `Control`, `WindowHost` and `NewControls` on the
    second commit. Its sanitizer run of the whole `Embedded` suite stopped early at the start of the UI Automation test
    client (a 20 second allowance, on a loaded machine) and was not run again: the branch's final proof runs it.

- [ ] **F32 A page that application code deletes during its own detach is freed again.** Low. To verify first.
  - **From the same review, by reading; older than part 2**: `PageHost::FinishTransition` and
    `PageHost::ReleaseRetiredPage` do not test the page's lifetime after its detach, so they delete it again; in
    `PageHost::SetPage` the dead pointer stays in its slot, and `AttachPagesWhole` can then call it.
    `Panel::ClearChildren`, `TakeChild` and `AddChild` do guard against a child deleted in its own callback.
  - **To decide first**: whether an application may delete a page that the `PageHost` owns; nothing says so.
- [ ] **F33 A row dropped just before the first row in view lands above the view.** Low. To decide first.
  - **Found on 24 December 2026, while a drop was made to keep the view (`D3` of the plan of deferred tests); older
    than part 2 (the scroll anchoring of `W10.1`)**: the first row in view anchors the view at a data change, so a row
    dropped Before it is put above it, out of sight. Seen once with a temporary probe on the embedded host: the offset
    went from 252 to 280 DIP and the dropped row was one row above the view.
  - **To decide first**: whether the dropped row must show. The offset would then stay, and the first row in view would
    move down by the dragged rows.
- [ ] **F34 With several rows selected, a first row in view that is under another selected row still takes the view
  with it at a drop.** Low.
  - **Left by the same change**: at a drop the `Tree` recognises the pressed row, the rows under it and the other
    selected rows, without a model call; a row under another selected row needs a walk up its parents. The same holds
    for any drag whose delegate publishes its move after the `Tree` has painted again: that paint's first row anchors
    the view (the rows' glide has the same limit).
- [ ] **F35 A dragged row scrolled out of view during the drag appears at once at its place, and gliding rows pass over
  it.** Low. A look only.
  - **From the review of the same change, by reading; not seen on screen**: a row the drag's paints did not draw has no
    start place, so after the drop it stands at its place at once, with no background of its own and not drawn above
    the others, while its children and the rows between glide across it. The contract says so for any row that was not
    in view; before the change the view followed the children and the row was just above the view. In the test's case
    of that kind (a child of the dragged row first in view), of 9 rows that move 7 glide: which two do not was not
    examined.
  - **The way, if it is wanted**: when any row of the dragged rows glides, draw all of them above the others.
- [ ] **F36 The rich preparation probe built by hand does not compile.** Low. No user sees it; no script builds it.
  - **From the closing checks of the part 2 branch (25 December 2026), compiled once by the conductor**:
    `Tests/Embedded/DxUi.RichPreparationBenchmark.vcxproj` (Debug, x64, `TargetRoot` the checkout) stops at line 28 of
    `Tests/Embedded/Embedded.Tests.RichPreparationBenchmark.h`: error C3861, `StoppedTestClock` is not found. The
    helper is in `Tests/Support/Support.Tests.EmbeddedClock.h`, which the header does not include and whose folder is
    not among the project's include directories. `main` has the same line, and the header's last change (`211e7a6f9`)
    is on `main`: the fault is older than part 2. Only Debug was tried.
  - **What part 2 touched there**: one line of the probe's `main` that turns the Debug mark off and, at the close, the
    include that line needs (`<DxUi/Diagnostics.h>`). The compile reported no other error.
  - **The way**: include the helper and add its folder to the project, compile in the three configurations, then decide
    whether a script builds the probe, so that it cannot rot again, or whether it goes.
