# Changelog

Entries are generated from [Changes](Changes/README.md). Existing release notes remain in their original locations.

## Unreleased

- Hiding or minimizing a native window now releases cached blur surfaces. Showing the window again rebuilds the backdrop.
- Hiding a window immediately after its first frame now returns its large graphics buffers on drivers that kept them allocated until device shutdown.
- Give the embedded first-paint and slider fixtures an explicit motion policy on desktops with animations disabled. Split the rich-text geometry checks into smaller functions for the ARM64 Release compiler while keeping the pixel and caret assertions. Read the embedded thread recorder callback slot explicitly so ARM64 Debug retains the registration check without a volatile-mode warning.
- Preserve Markdown formatting when deleting a keyboard selection and join lists consistently during rapid input. Add table insertion above and to the right and keep sparse columns safe when moving them.
- Reduce crossings in cyclic flowcharts and state diagrams by ordering arrival ports from the actual lanes, shortening parallel routes and reserving room for the remaining bridge. Check F01–F04, grouped F03 and the state and class examples.
- Draw marks that other themes draw in the selection colour in a colour that reads in high-contrast themes. In a
  high-contrast theme whose selection colour is dark on the dark window, the Hyperlink button text, the ProgressBar
  fill, the Slider touch halo, the busy glyph of a Grid row and header, the icon of an unselected List or Tree row
  and the focus stroke (the border of a focused text field and combo box, the caret and the rectangle of the current
  unselected row) were hard to see. A mark keeps the selection colour when it reaches 4.5 to 1 against the window
  background, and otherwise takes the accent when that does, else the text colour. Light, Dark and Rainbow themes do
  not change.
- Give the grid touch-pan regression an explicit animated theme so it checks overscroll and capture cleanup on every runner.
- Center matrices and arrays on the math axis and keep outer solid and dashed rules clear of cell text. Cover inline and display geometry with measured font metrics.
- Let hosts select the active table row, column or table in Rich mode.
  Preserve the reading position during a temporary read-only action.
- Drag a TabControl tab to a new place in one move, committed at the drop.
  - `SetOnTabReordered` now runs once per drag, at the drop, with the starting and final index, and not at all when
    the tab is dropped where it started; before, it ran at every slot the tab passed.
  - The strip previews the new order while the tabs, pages and selection keep theirs; Escape, a lost capture or a
    change of the tabs or of the control cancels the drag.
  - A drag repaints the header band only, schedules no tooltip, shows no hover and allocates nothing per move.
  - Near the edge of an overflowing strip the strip scrolls at up to 600 DIP per second, mirrored in right-to-left.
- Render Mermaid Timeline with ordered period columns, repeated dates, section
  headings and wrapping event cards. Invalid or over-limit timelines retain the
  original fence. Native and embedded regressions cover source recovery, layout
  bounds, visible ink and the pinned Timeline example.
  Enable large object files for the control tests so MSVC can compile the
  expanded Markdown suite with AddressSanitizer.
- Keep nested flowchart frames around their routes, make clear paths through
  group boundaries straight, order shared ER ports by their opposite entity
  and move crossing bridges away from nearby elbows and captions.
- Add compositor layers to native hosts in composition presentation mode, library-internal (plan item W5.9, first
  slice): a subtree can be held in a DirectComposition surface of its own above the main surface. Only a diagnostics
  test seam promotes a subtree; no control uses the mechanism and there is no public API, so nothing an application
  can notice changes. An embedded host or a host in `HwndSwapChain` mode never creates the layers' state, and without
  it a panel's paint pays one null test. Promotion by the controls, compositor motion and its use by animations are
  planned work (`Rendering_Win32Host.md`, "Compositor layers").
- Separate Mermaid state and class arrows at shared nodes, straighten clear approaches and draw small bridges over crossing lines. Native geometry and pixel tests cover the upload, circuit breaker and document model diagrams.
- Draw continuous proofing waves across adjoining formatted text. A native pixel regression checks light, dark and high-contrast themes.
- Pack mind maps by branch size, shorten flowchart returns and align decisions. Keep editor scroll stable on toolbar focus changes and honor high contrast in recorded diagrams. Geometry, scroll and SVG regressions cover the new behavior.
- Preserve intrinsic table words, use visible caret boundaries for graphical navigation and modifier deletion, and offer an opt-in code-block Copy action with clipboard confirmation and reduced-motion support.
- Route long Mermaid connectors through measured clear corridors while keeping their authored endpoints and labels. Exercise F01–F04, grouped lifecycle and dense joins in native geometry tests.
- Asynchronous Grid models, first slice (plan W10.3): a `Grid` model that also derives from the new optional
  `IGridRowAvailability` (`DXUI_HAS_ASYNC_MODELS`, `ModelRowState`, `ModelRowRun`) reports which rows it has; the Grid
  finds it once in `SetModel` and asks one `GetRowRun` per run of rows in a paint. A row that is not Ready keeps its
  identity (ids, counts, groups and columns are read as always) but its `GetCellData` and `GetRowStyle` are never called
  by the paint: it draws its fill, separators, selection, hover and focus, and in each cell a placeholder bar.
  - The bar lies in the cell's content rectangle, 8 DIP high with a 4 DIP radius, 40 to 85 % of the content wide by a
    hash of the row id and column (the same row always draws the same bars), from the leading edge of the column's
    alignment, mirrored right to left; a checkbox column gets a 12 DIP rounded square. Its colour is the row's text
    over the row's fill at 10 % (12 % dark, 25 % selected; `errorText` at 20 % for a failed row), an outline in High
    Contrast. No bar shows before the pending episode is 150 ms old; data that arrives is never delayed.
  - A pending row's bars pulse slowly (`curve.loop`, 2,000 ms): full, half and full opacity again from the instant they
    show, every bar of the Grid in one phase. One step every 50 ms, not every frame, repaints only the rows showing
    pulsing bars and reads and allocates nothing. A failed row's bars stay still; under reduced motion all do, and a
    Grid resting on pending rows asks for no frame.
  - The Grid asks `RequestRows` for the rows in view with one viewport of overscan each side when a pending row it
    painted lies outside the last want, holds the request until a fast scroll has rested 50 ms, and sends an empty want
    when hidden or removed from its host; nothing is sent to a replaced model. `Grid::NotifyRowStatesChanged` repaints
    only the arrived rows in view and reads nothing; a stale generation (`GetRowRequestGeneration`), a model that is not
    an availability, or a call from another thread is refused. `SetPendingStateText` and `SetFailedStateText` store the
  accessible status texts.
  - New counters `lists.gridRowRuns`, `gridRowRequests`, `gridRowArrivals`, `gridStaleArrivals`,
    `gridPlaceholderCells`. A model that does not opt in makes the same calls as before. Not yet: the Tree, tokens and
    documentation.
  - The Grid's other readers leave a pending or failed row's content alone, one `GetRowRun` per run. Its identity stays
    synchronous: hit testing, selection, ranges, select-all, keyboard navigation and focus are unchanged. The
    animation probe skips pending rows, so a Grid resting on them asks for no frame beyond its pulse steps. A hovered
    pending row draws hover but shows no tooltip, also when it arrives under the pointer; the next pointer move shows
    it.
  - A press on a pending row selects and focuses it and reads no cell (a pending cell is not a checkbox); a
    double-click activates it; `ToggleCheckboxCell` and the checkbox key refuse it. Ctrl+C with any selected row
    pending or failed is refused: the key stays unhandled, the clipboard keeps what it has, nothing is requested.
  - `InspectFocusedCell` and `IsFocusedCellClipped` answer false for a pending row; `GetCellLayoutMetrics` gives the
    metrics of an empty text cell; `GetVisibleWorkMetrics` counts its cells in the new `visiblePendingCellCount`; the
    debug visual states of a row and a cell report `pending`, `failed` and the placeholder's colours.
  - UI Automation reads no content of a pending or failed row either (the snapshot, a selected row out of view,
    `GetItem` and a cell's actions), one `GetRowRun` per run. The row keeps its index, id and count; its Name is the
    pending-state text ("Loading" by default), or for a failed row the failed-state text ("Unavailable" by
    default); its cells have no Name, that text as ItemStatus, and no Toggle, Value or RangeValue pattern.
  - Rows that change state in view publish again; only the focused row raises its Name change, when it arrives, fails,
    or is pending again after a failure. No other row, no structure, focus or selection change; rows that become
    pending by scrolling raise nothing.
  - The Grid keeps its asynchronous-row state in one block allocated for a model that is an `IGridRowAvailability`:
    a Grid without such a model grows by one pointer.
- Fix the cursor over controls inside a `ScrollPanel`: a `TextField` there showed the arrow instead of the text cursor,
  and a `Splitter` divider or a `Grid` column edge there showed no resize cursor. `ScrollPanel::ResolveCursorKind` now
  answers what the child its pointer events go to answers (the captured child, an overlay child, or the child under the
  pointer), at that child's own position, so nested panels and transformed children work too; its own scrollbar and
  empty content keep the default cursor (`TestNativeCursorInsideScrollPanel`).
- One virtualizer, first slice (plan W10.1): a private list-extents primitive (`src/Support/ListExtents.h`) holds the
  vertical extents of a list of any length as one default extent and sparse exceptions, in `double` with 64-bit
  indices; its memory follows the exceptions, never the row count, and every query (a row's top, the row at an offset,
  the rows in a viewport with overscan, paging, bringing a row into view, scroll anchoring) costs a logarithm of the
  exceptions. `Tree` now does all its row arithmetic through it with no change of pixels or behaviour: a million-row
  tree scrolls, hit tests, pages and reveals reading only the rows in view and builds no id index when its model
  answers lookups. New: when the application calls `Tree::NotifyDataChanged` after rows were inserted or removed
  above the viewport, the rows in view stay where they were (the first row painted is looked up once by id and the
  offset moves by the distance it moved), unless that row is gone, the tree's own expand or collapse made the change,
  or a wheel spring, fling or pan is moving the list. New counter `lists.listExtentsSteps`. The primitive also snaps
  an offset to an item boundary (at or before, nearest or at or after), aligns a scrollable extent to the next item
  top and gives a resting offset, the rules the `Grid` keeps today. The `ComboBox` popup now places, hit tests, pages,
  reveals and clamps its rows and its scroll bar thumb through the primitive with no change of pixels or behaviour,
  and finds a row's place in its filtered list by a binary search instead of a scan: a paint, a hit test or a key
  reads only the rows it shows, whatever the item count (new counter `popups.comboBoxPopupRowsRead`). `Grid` now
  places, hit tests, pages, reveals, clamps and rests its rows and group headers vertically through the primitive with
  no change of pixels or behaviour; it keeps the extents beside its cached group layout, rebuilds them only when the
  groups, the row count or a height change (new counter `lists.gridRowExtentsBuilds`), and a paint, a hover, a key or
  a scroll step of a million-row grid reads only the rows in view.
  - The menu popup now places, hit tests, clamps, reveals and finds its first painted row through the primitive, over
    rows of different heights and its padding, with no change of pixels or behaviour: its paint, hit test, reveal and
    clamp read a few rows whatever the item count.
  - A `Grid` hover change or paint no longer allocates the list of rows in view or the buffers of the cell it hands
    `GetCellData`: both are reused (the cell itself stays on the caller's stack, so a model that destroys the grid
    may still write it), so a hover frame over cells with no tooltip allocates nothing of DxUi's own, and a model
    that assigns into the cell's strings allocates only while they grow. The reused buffers keep the largest
    capacity a cell needed until the grid is hidden, leaves its host or gets a model; a hover over a cell that has
    a tooltip (an explicit one, or a caption its row clips) hands the host the cell's text with its storage on every
    move, changed or not, and may allocate.
  - A change of the hovered `Grid` row repaints only the row left and the row entered: the controls beside the grid
    are not repainted, with the same pixels as a whole repaint. The grid asks its model only for the cells of the rows
    the repainted region meets: those two rows when rows lie on whole pixels, and at most one neighbour on each side
    more when they lie between pixels (120 or 150 %, a fractional scroll offset). Multiline cell text is now clipped to
    its row, so ink past the cell's insets (stacked marks) no longer reaches the neighbouring rows.
- Glide moved items after a layout change from one shared recorder (plan item W5.5, first slice: the Tree). A `Tree`'s
  expand and collapse now move its rows on `spring.spatial` instead of the 320 ms eased slide, and look different: on
  an expand the new rows slide down as one block from under the parent row, clipped at its bottom edge and fading in,
  with the rows below them, instead of spreading out from a stack under the parent; on a collapse one picture of the
  leaving rows the viewport shows, made as the collapse starts, slides up under the parent and fades out while the rows
  below follow it. The rows move like a drawer that stops at its place: the spring's overshoot is not drawn, and the
  glide lands one frame after the first frame that draws them within half a device pixel of it, at the same time at
  any row count (333 ms at 30 Hz, 300 ms and 18 frames at 60 Hz, 292 ms at 144 Hz, 283 to 288 ms at 240 Hz), with no
  frame asked after that; a second toggle mid-glide continues the rows from where they are drawn, with their speed.
  Row offsets are drawn on whole device pixels, so text does not blur while it moves.
  - The glide no longer copies or keeps any row record, sorts nothing and has no row cap (the 4,096-row limit is gone):
    it holds one 584-byte block whatever the model's size, plus the collapse's picture (354,432 bytes for a folder that
    fills `FX11`'s tree at 100 %), counted with the page transition snapshots in
    `EmbeddedStatistics::pageSnapshotBytes`. A `Tree` hidden mid-glide (itself or an ancestor) lands it at once and
    releases the picture, instead of holding it until shown again; a toggle while the `Tree` is not shown (hidden,
    under a hidden ancestor, or on the page a `PageHost` is leaving) starts no glide and makes no picture. No animated
    frame allocates except to lay out a row new to the view (the host's table of transition brushes is sized at the
    end of its first painted frame, not at the first fading one), and none measures or arranges.
  - A fifth band of rows while four are in flight puts the earlier band nearest its rest at its layout at once, never
    the band the change makes; the scroll a change makes has a band of its own beside them.
  - A model that keeps the default lookup has its id index built from all visible rows on a toggle whose delegate
    publishes the change (animated or not), from the `Tree`'s second lookup on; the collapse's picture has a budget of
    its own, not shared with the page snapshots.
  - A toggle that does not glide and changes no row (an empty folder, a delegate that loads the children later, a
    refused toggle) leaves a glide in flight and its picture as they are; a published toggle that keeps the row count
    but may have changed the rows (an accordion) lands it. A collapse of rows still fading in (its folder's own
    expansion reversed, an inner folder's too) keeps the fade they show. A collapse near the end of the content, whose
    scroll offset clamps, glides every row from where it was drawn, also beside four bands in flight and when a later
    toggle scrolls the other way; a clamp larger than the viewport lands at once.
  - Toggling the last child of a folder whose rows are still sliding in no longer makes the folder's rows jump by the
    child's rows and lose their fade (and a collapse there no longer shows its picture at 0): two bands merge only when
    they move the same rows, so two appends in a row keep the first one's place and fade too.
  - A folder expanded again while its collapse still slides, whose delegate reloads fewer rows, no longer makes the rows
    below jump up and shows the reloaded rows at the collapse picture's fade instead of at once: each band is drawn on
    the side it started from.
  - A toggle whose delegate also changes other rows (an accordion, a list that keeps one folder open) lands the glide
    instead of sliding the wrong rows; it reads the row after the item once before and, on an expansion, once after.
  - `Tree::DebugGetExpansionRecords` now always returns an empty span, and `Tree::DebugGetExpansionProgress` reports
    how far the rows have travelled. A collapse requested at the very instant of the expand it reverses (before any
    frame moved the rows) no longer animates, since the rows are already where the collapse leaves them.
  - Fixed: a `Tree` asked for one more animation tick after any of its motions (chevron, expansion) had landed.
  - New: `StackPanel::SetLayoutTransitionEnabled(true)` (off by default) glides the children an `ApplyLayout` moved from
    where they were drawn on `spring.spatial`, fades in and grows an added child from 0.92, and removes a child at once;
    hit testing, focus and UI Automation use the final layout at once. Nothing glides at the first layout, after a
    size, DPI or flow direction change, under reduced motion or while hidden; off, nothing changes and nothing is held.
    `FlexPanel` and `FormPanel` have the same two functions with the same contract (a wrapped child glides in X and in
    Y; in a `FormPanel` the fields after a field that grows glide, by rows when it has columns).
- Crisp geometry (plan item W5.13): hairlines sit on whole device pixels, and text keeps its pixel row while it slides.
  - A control outline, a separator and the other 1 DIP borders are now 1 DIP rounded to whole device pixels, at least
    one (one pixel at 100% and 125%, two at 150% and 175%), drawn inside the pixel-snapped outline at full coverage
    instead of a 1 DIP stroke centred on the edge, which spread over two pixels at partial alpha. Every outline
    therefore sits half a pixel further in than before, and an opaque fill under an opaque border stops under the
    stroke so its corners show no fill colour outside the border. This covers `DrawRoundedRect` (buttons, text fields,
    cards, check boxes, combo boxes, tooltips and the other rounded outlines), `Separator`, the tab shape and the
    `TabControl` content border and header divider, the split `Button` and `ComboBox` dividers, the `Grid` outline,
    header line and column and row separators, the theme preview swatches, the color picker field and hue strip, and
    menu separators. The `Grid` paints inside its pixel-snapped bounds, with its outline drawn last.
  - A shape whose border has its fill's colour is now its snapped rectangle alone, 1 DIP smaller than before (0.5 DIP
    per side), so it is its stated size: the `ProgressBar` track (2 DIP, was 3), the `ComboBox` focus accent (3 DIP,
    was 4), the `Tree` reorder marker (2 DIP, was 3), and the `CheckBox` and `RadioButton` hover pill and the toggle
    row fill (inset 1 DIP from the bounds, was 0.5).
  - Popup, menu and button rims follow the same rule: the overlay material's outer border, inner border and top rim,
    the shared transient surface's border (2 DIP in high contrast) and inner rim, the `Button` chrome border and split
    divider, the `Slider` tick marks and the menu slider thumb border. A border rectangle narrower or lower than two
    border widths is filled with the border colour.
  - A render transform that is a pure translation now moves its subtree by whole device pixels vertically in every
    frame, so text no longer shimmers against its box while it slides; horizontal motion is unchanged and lands
    exactly on its target. A rotation or a scale on its own is drawn as before. Hit testing and UI Automation follow
    the drawn position. At 125%, 150% and 175% such a subtree is drawn at 96 DPI with the display scale in its
    transform, so its text keeps its pixel row against its box in every frame too (before, it was one pixel off in
    about a third of the frames of a slow slide). This holds at rest under a static translation too; where that
    translation is whole DIPs the pixels are the same as before (colour emoji can differ by a few levels), and
    elsewhere the text is drawn on its row and so differs from before. A translated control inside a scaled or rotated
    ancestor is drawn as before, and without a render transform nothing changes. Inside such a subtree a rotated
    control is drawn as before, but a scaled one is antialiased differently, its text above all (measured at 1.5:
    up to 1,490 pixels by up to 169 levels a channel, no shape moved by a pixel); skew was not measured. An
    application's paint code must take
    the display scale from `ControlHost::GetPaintScale`, never from the device context's DPI (96 inside such a
    subtree); the `Grid`'s icon delegate keeps getting a context at the surface's DPI. A `PageHost` transition inside
    a sliding subtree now keeps its page's text on its row against its card too (before, it moved by a row in up to 35
    of 40 frames at 175%).
  - New `ControlHost::GetPaintScale()`: the device pixels per DIP of the surface being painted, exact also at an
    embedded view's fractional DPI (141.3 / 96, where `GetDpi()` gives 141), and the same inside a translated subtree.
    Paint code sizes bitmaps and snaps lines with it; `GetDpi`, `DipsToPixels` and `PixelsToDip` are unchanged.
  - A `PageHost` transition that starts inside a translated subtree at 125%, 150% or 175% now draws its first frame
    like the next ones: before, the frame that made the transition's pictures could show the incoming page enlarged
    by the display scale, seen when a page change interrupted a running transition.
  - Inside such a subtree a page a `PageHost` transition paints live keeps its size below a rotated parent (before,
    it was drawn the display scale too small under a quarter turn) and its text on the row it has at rest.
  - `DrawButtonChrome` called by an application's paint code without a host now draws its border on whole device
    pixels inside a translated subtree too (before, it blurred over two pixels there at 125%, 150% and 175%).
  - A render transform that is a pure translation now moves its subtree by exactly its value also when it is composed
    about the control's centre: before, at 125%, 150% and 175% a move of one pixel landed up to 0.000023 pixels off
    horizontally, so rounded corners, the caret and a toggle's knob differed by a level or two from the same control at
    rest moved by that pixel.
  - The `Grid` draws its outline on every paint, also one that a data change ends early; its row focus ring starts
    inside the two-pixel outline at 150% and 175%, and its row fills stop on whole device pixels so they no longer
    cover part of the separator above them.
  - The `Grid`'s scrollbar thumbs stay inside its outline: each is kept one border width plus its inset from the
    outline's outer edge, so a thumb is one border width narrower (or shorter) than before at every scale, 100% and
    200% included.
- Scrolling feel (plan W5.7): a wheel notch in `ScrollPanel`, `Grid`, `Tree` and `RichTextEditor` animates to an
  accumulated target with the `SpringSpatial` spring instead of jumping (the exact sum of the notches however long the
  wheel is held; in an embedded view the spring's frames publish UI Automation incrementally, the wake that starts it
  included), and moves the user's wheel lines; a precision touchpad's fraction of a notch moves at once and
  pixel-exact. `Grid` scrolls by pixel (keys still bring the focused row fully into view and land on a row). A touch
  contact (and a pen without its barrel button) pans `ScrollPanel`, `Grid` and `Tree` once it moves 8 DIP along a
  scrollable axis, taking the gesture from the child it pressed (no click), unless that child keeps its drag (a Slider
  along its axis, a Splitter, a scroller that scrolls that way, text a pen selects); the release flings with a
  least-squares velocity and exponential decay, and an overscroll shows an invertible rubber band that springs back; a
  nested scroller at its bound hands the drag to the enclosing one, as the wheel does. `Grid` and `Tree` press a touch
  row at its release, so a pan selects nothing; a sideways swipe is no tap, a touch drag never reorders `Tree` rows, and
  a press that catches moving content activates nothing. A mouse press of any button (in a `RichTextEditor` too) or a
  scroll bar press stops the motion; any key ends a pan inside the range, and a key the list handles also stops its
  wheel spring or fling (a modifier alone does not); a scroller hidden, disabled or removed mid-pan or mid-bounce lands
  inside its range at once, without asking the application's model, and what the application reads
  (`ScrollPanel::GetScrollOffset`, its callback, `GridVisibleWorkMetrics`) stays inside the range while the rubber band
  shows, while anchors (context menus, tooltips, caret and IME rectangles) follow the content as drawn; a grouped `Grid`
  keeps its scroll extent, so a fling frame walks no group, and its body walk visits only the groups in view. `Grid` and
  `Tree` keep their offsets in `double` (content beyond 2^24 DIP keeps exact row tops;
  `GridVisibleWorkMetrics::verticalScrollOffsetDip`) and paint 16 DIP edge fades over scrolled content
  (`ThemePalette::scrollEdgeFadeDip`, none in High Contrast). `ComboBox` lists scroll the user's wheel lines of items
  per notch, a touchpad moving an item per line's share of a notch; menu popups keep one item per notch. Reduced motion
  keeps every scroll immediate. `ScrollPanel` overrides `Tick` and advances its motion in `Panel::Tick`: a subclass that
  overrides `Tick` must call its base class's `Tick` (either), or its wheel, fling and bounce never move the content.
  `PointerDetails::timeUs` (additive) carries each pointer sample's time; a window host fills it from the pointer's
  performance count and stamps any event without one, and the embedded host stamps it from the application's clock.
- Overlay materials no longer read the screen (plan item W5.12). A context menu or MenuBar popup window now takes DWM's
  transient backdrop (`DWMSBT_TRANSIENTWINDOW`) for every overlay material, with small rounded corners, and its window is
  the menu surface's tight bounds: DWM draws its border and shadow, and no rectangle of backdrop shows around it. DWM's
  backdrop and border follow the theme's light or dark mode, and a menu for which DWM refuses any part of this (the
  backdrop, the corners, the frame or the light or dark mode) draws the Solid material instead of a nearly transparent
  one. The
  `ComboBox` list and a `PaintTransientSurface` whose backdrop holds no capture blur the view's own surface while they
  paint, so content that changes behind an open list shows through it in the same frame instead of the picture taken when
  it opened. Each list copies and blurs only what lies under it and its blur's reach, so the work of a frame is bounded by
  the lists' own areas, and a list's picture never depends on another list; region frames under a blurred list equal whole
  frames.
  High Contrast draws the solid themed fill, and so does an overlay whose blur cannot be made in a paint. The memory the
  blur keeps stays below about 37 MiB per view, whatever the size and shape of the lists, is kept while a list stays on
  screen (also through frames that repaint other parts of the view), and is given back at the end of the frame that closes
  the last list and when the window is minimised or hidden. DxUi makes no GDI
  capture any more. Two visible changes for applications: `CaptureTransientSurfaceBackdrop` is kept so existing code
  compiles, but it captures nothing (it returns a backdrop without a capture), so a transient surface no longer shows
  anything from outside the view, such as the desktop behind the window; and a `TransientSurfaceBackdrop` without a
  capture, which used to draw no backdrop at all, now blurs the view behind the surface. An application that fills the
  capture fields itself keeps its picture. New design tokens `material-*` give each material's blur and backdrop opacity.
  - Moving the pointer from one control to another inside the same `ScrollPanel` now repaints both at once; before, the
    old control kept its hover colour until something else asked for a frame.
  - A right-to-left `TextField` no longer moves its text a little further at every repaint, so the text no longer
    shifts when the field turns left-to-right again or is moved into another panel.
  - A hidden page of a `PageHost` is no longer drawn: before, its controls showed where the page had last been laid out.
  - A right-to-left editable `ComboBox` with text wider than the box no longer moves its text at every repaint.
  - A control whose edge lies exactly on the edge of a scaled `ScrollPanel`'s viewport is now repainted, and its
    animations keep running: before, a faint line it draws along that edge could stay out of date.
  - The shadow of a menu, a `ComboBox` list or a flyout drawn with an offset (inside a shifted panel, for example) now
    lies under its surface: before, it was shifted by that offset a second time and showed beside the surface.
- Move the controls' state changes onto the motion core (plan item W5.4, first slice): each moves under a shared design
  token (spring.micro for hover, focus and press, spring.control for values and state, spring.spatial for a selection's
  position), retargets in flight from the value and velocity it shows, asks for no frame at rest and lands at once
  under reduced motion, before the control's first paint through the library's paint walk, while its own visibility
  flag is off and while it is disabled (under a hidden ancestor a control still moves, unseen, and shows where the
  host's clock puts it once shown). The motion lives in a block allocated on a control's first animated change and
  freed by its next tick at rest, so a Button, Toggle, Checkbox or RadioButton is 80 bytes smaller at rest. A shared
  motion probe counts every control's motion starts and landings and freezes paint at a chosen progress for tests and
  captures, replacing the per-control progress probes (their public Debug readers remain and now say what they return).
  In-between colours drawn inside a transition no longer add an entry to the host's brush cache, and the pool of
  transition brushes returns to its rest size on the frame where the transition lands when that frame is whole or
  nothing else is animating, and otherwise within a few frames, also when only regions repaint.
  - Button family: a Button's hover and focus tint, press and disclosure chevron, a Toggle's knob position and diameter
    and its track fill and border, a Checkbox's check mark, indicator fill and indeterminate dash and a RadioButton's
    selected dot move; the focus ring fades with the focus. A caption button's hover wash now fades in and out, and a
    toggled button's border fades in with hover and focus instead of appearing at once.
  - Slider: the thumb's hover and press look, the touch halo and the value move. A press on the track eases the thumb
    to the pointer, and from the first pointer move with the button held the thumb follows the pointer exactly; a
    release without a move lets the jump finish. `SetValue` with the value the slider already has does nothing, so a
    change handler that echoes the value keeps the keyboard motion. This is a change: that call used to stop a pending
    thumb animation, and in this version no public call stops a running thumb motion. A touch press and its release
    never show the hover look: the thumb goes between its rest and pressed sizes directly, and a mouse arriving while
    it returns takes it on to the hover look from the size it shows, without a jump.
  - ProgressBar: the determinate value now moves; the indeterminate sweep runs on the host's clock, in phase after
    being held unseen, and stops when determinate, paused, hidden, disabled or under reduced motion.
  - ThroughputGraph: the newest value and the current-value marker move; `SetTransitionDuration` is kept for source
    compatibility and has no effect.
  - PageIndicator: the selected dot moves between pages and its focus ring fades.
  - TabControl: the selected tab's chrome moves between tabs, repainting only the header strip it crosses, and its
    focus ring fades; a press on a tab of an unfocused tab control moves the chrome from the tab it showed.
  - Splitter: hover, drag and the focus ring move on spring.micro; a subtle separator's handle fades in.
  - NumericStepper: the step buttons' hover and press move on the Button family's spring.micro fields.
  - ColorSwatch: hover, press and the focus border and ring move on spring.micro.
  - ColorPicker: the focus ring fades on spring.micro.
  - Rules that hold for all of them: a second change of a control retargets its motion instead of starting another; a
    control at rest holds no motion state and asks for no frame or tick; reduced motion (`SPI_GETCLIENTAREAANIMATION`)
    lands every change at once; in High Contrast the focus ring and the focus tint draw at once on the frame focus
    arrives and leave on the frame it goes, with no fade; a state set before the control's first paint through the
    library's paint walk lands at once, so nothing slides on the first frame.
  - Changes an application can notice: a control whose `Paint` the application calls itself (it is not painted through
    a `Panel` or the host's root) never animates, and every change of it lands at once; hover, focus and press
    no longer take a fixed 140 ms but follow the spring.micro token (150 ms response), the disclosure chevron follows
    spring.control instead of a fixed 240 ms, and a press, which used to snap, now eases.
  - Public members that drive nothing now: `ThroughputGraph::SetTransitionDuration` has no effect.
    `Button::DebugGetHoverAnimationProgress`, `DebugGetFocusAnimationProgress` and
    `DebugGetDisclosureAnimationProgress`, and `Slider::DebugGetHoverAnimationProgress` and
    `DebugGetPressAnimationProgress`, are read-only probes: they return the progress (0 to 1) the control's last
    tick showed, the target at rest, and drive nothing. `EvaluateEasing` stays a pure public function; no control
    except the `Tree` calls it any longer.
  - The embedded test program's `--capture-control-motion=<directory>` option writes the catalog rows' pictures frozen
    at progress 0, 0.5 and 1 (Light, Dark, High Contrast; both directions) as PNG files with a `tiles.tsv` of pixel
    hashes; the evidence is under `Measurements/PerformanceAndMotion_2026-11-13/W5.4/frozen-progress`.
- Draw `PageHost` page transitions from the pages' content instead of an accent rectangle (plan item W5.6): the outgoing
  page fades out from one snapshot taken at the transition's first frame, the incoming page fades and slides in live, and
  the control named by `SetPage`'s connected key flies from its old rectangle to its new one on `spring.spatial`, its old
  picture cross-fading into its new live paint, so it is never shown twice. It flies only when both ends are drawn whole
  and opaque in their pages (not cut by a scrolled viewport or a clip, not under a faded panel, not under a later
  overlapping control); otherwise the page transition runs without it. No layer resource is created in any transition
  frame (FX11's page slide at 30, 60, 144 and 240 Hz) and the transition allocates nothing after its first. A later
  panel's visible children count as later controls (a floating button in a group panel left at empty bounds stops the
  flight), and an element that reaches into the corner band of a rounded clip above it does not fly. A transition
  frame repaints the `PageHost`'s bounds only, no longer the whole view, and only its landing frame repaints the whole
  view. A `Tree` reuses its row record from paint to paint (a model that assigns into its
  strings lets a repaint allocate nothing); before each `GetVisibleItem` call every field of the record is back at its
  declared default (strings empty, no parent), so a model may set only the fields it uses and rely on the others being
  defaults, never on values of an earlier row or another tree; and the frame schedule's list of due controls now grows together with its list of requests, so a wake allocates only when a
  tick inside it adds a request beyond the most the schedule has held at once (bounded and amortised). The first frame equals
  the live paint on WARP within 1 level on antialiased edges only. Text in a transition stays grayscale in a ClearType
  window, as it was before (Direct2D draws text inside a layer grayscale). Snapshots take at most 16 MiB per `PageHost`
  (until the W9.8 cap; up to twice that during the one paint that makes a retarget's composite, which is drawn from the
  interrupted transition's snapshots): a larger page (a 4K page is 31.6 MiB) is painted live for its transition instead, and the bytes
  held are reported in the new `EmbeddedStatistics::pageSnapshotBytes`. Nothing of a transition, its device context
  included, is kept once it has ended. A `SetPage` during a transition continues from
  what is shown, with the interrupted page's position and velocity (an element in flight then travels and fades with
  that picture instead of flying on); on a view larger than the budget allows, the fading
  content is then shown at a reduced resolution. A size, DPI, flow direction or device change during a transition lands it at once
  on the incoming page, also between a retarget and its next paint, and hiding the `PageHost` lands it and releases its
  snapshots. A connected transition now lasts until its flight lands (about 620 ms instead of 250 ms), and the pages
  receive input again only then; until then a pointer inside the `PageHost` reaches nothing, neither the pages nor what
  lies beneath it. At `SetPage` the outgoing page's input ends: a capture or touch or pen contact held inside it is
  cancelled, a focus inside it is cleared (again, once, when a focus-lost handler puts it back), its scrollers' pans,
  flings and wheel springs stop where they are drawn, and a tooltip of one of its controls ends at the next frame, so no
  key, move, release or wheel turn reaches it while its picture leaves. The library sets no new focus: the application
  sets it into the incoming page, and a focused source shows no focus ring from the first transition frame on. Its hover,
  and a list, menu or popup not tied to the focus, stay until the next message or landing.
- Keep a host-drawn string that draws only plain glyph runs on one line as the glyph runs captured from its layout, and
  release the layout (plan item W6.5, the capture and draw of the Grid's W9.4 cells generalised to any render target):
  about 434 B per retained string all-in against about 18 KB, so FX12's 1,014 strings hold 0.44 MB of heap instead of
  18.2 MB on the hardware adapter and on WARP, and FX5's 34 strings 15 KB instead of 614 KB. Colour fonts, several lines,
  trimming signs and strings first drawn rotated or mirrored keep their layouts; an entry held as runs that meets a
  rotated draw rebuilds its layout once. WARP pixels equal DrawTextLayout byte for byte in Latin, right-to-left, CJK,
  combining-mark and fallback-font text at 96, 144 and 192 DPI, and the W2.1 equivalence oracle stays exact. Glyph runs,
  the Grid's included, now round the baseline as DirectWrite does under a transform whose translation is a fraction of a
  DIP above 96 DPI (a pixel off before), and a scroll step's capture reuses released run storage instead of allocating.
  The judged FX12 frame CPU comparison on a quiet machine remains open.
- Every control can be turned, scaled, faded and clipped without changing its layout (plan W5.3, `DXUI_HAS_RENDER_EFFECTS`):
  `Control::SetRenderTransform`, `SetOpacity` and `SetClip` (a rectangle or a rounded rectangle, `ClearClip`), with
  getters that return the target, each at once or animated under a `PropertyMotion` and at once under reduced motion. The
  transform applies to the subtree about the centre of the control's bounds; an opacity between 0 and 1 draws the subtree
  as one group (a layer with no layer object, so nothing is created per frame); opacity 0 draws nothing (`PopupLayer` content inside is drawn at full opacity) but is still hit;
  the clip limits hits. Hit testing goes through the inverse transform, the paint region and culling follow the
  transformed extent, and UI Automation reports the box of the transformed bounds. A control without effects stores and
  pays nothing; `sizeof(Control)` is unchanged. Pointer positions reach a control in its own coordinates, and what is
  placed in the host from it is placed where the control is shown: context menus (from a right click or the keyboard),
  tooltips, the caret and IME rectangles, the text extents of the TSF and embedded text services and the embedded text
  hit test,
  `ComboBox` popups and `MenuBar` menu anchors. UI Automation's text range rectangles and its text `RangeFromPoint` follow
  a moved text control too. The caret, IME and text-service rectangles of a control inside a scrolled
  `ScrollPanel` now follow its scroll offset as well.
  A `ScrollPanel` hands its children pointer positions in their own coordinates, and an open `ComboBox` that is
  transformed keeps its popup open for a click on the popup where it is drawn.
  When a transform or clip moves a control under a resting mouse, hover follows it at the next tick in both hosts (the
  mouse only, never with a button held or a capture, and no work in a tick without such a change). The wake for it is
  asked only after the change is written, so an embedded application whose preparation callback destroys the control
  no longer leaves the setter reading freed memory; a host that cannot tick keeps the hover for its next tick.
  The mouse cursor is resolved where a transformed control is drawn, so a moved `TextField` or `Splitter` shows its own
  cursor there.
  Under a rotation or a skew, axis-aligned clips (a `ScrollPanel` viewport, text editors, `Grid`, `Tree`) and anchor
  rectangles are the bounding box of the turned rectangle; clipping containers under rotation or skew are not supported.
  - The text service's point query (`GetACPFromPoint`) and the rich text elements UI Automation exposes (the element
    found at a point, and the bounding rectangles of a semantic element and of a code block's copy button) now follow
    a transformed control too, as the extents and range rectangles already did. This includes a control inside a
    scrolled `ScrollPanel` (the point query) and the rich text editor's annotation rectangles.
- Native window hosts handle `WM_POINTER*` for touch and pen in their client area (plan W5.8): Windows no longer
  promotes those contacts to mouse messages, each contact keeps its own capture, pen pressure, tilt, barrel and eraser
  reach controls through the new `ControlHost::GetPointerDetails`, canceled contacts and a touch under a hovering pen
  (palm rejection) end without a click, and a touch held still for 800 ms clicks the secondary button when it lifts in
  place of Windows' press-and-hold, except on a control whose press is a held gesture (a Slider, a splitter, a
  scrollbar thumb), where the lift is an ordinary release. Each contact's role and button are decided at its press; a
  second contact's capture stays its own through nested message loops and the host's own capture release, and every
  capture ends, each control told once, at cancel mode, deactivation and another window's capture; a removed control
  is told and never reached again. One control serves one pointer at a time (a refused pointer stays refused until it
  ends), the mouse never drives, presses or ends a primary contact's gesture in either host, a press whose contact
  lifted in its handler's nested loop takes no capture and no slot in either host, and while a DxUi menu is open a
  touch or pen contact on any window of the thread goes to the menu as the mouse would (a press outside it dismisses
  it) and never reaches the controls behind it, while a contact's lift and leave on a window no DxUi host serves still
  reach that window. The contact whose press opened a menu, in either host whatever window owns the menu, is held as a
  mouse button would be: the menu stays open at its lift, which invokes and dismisses nothing even while another finger
  holds a row, and that lift is not delivered to the application. While a control is still handling a mouse press (the
  button is held), a touch or pen that presses is secondary, so the mouse's release still reaches its control (a press
  on empty space holds nothing, and a window host forgets a held press at deactivation, at its own loss of capture and
  when the mouse leaves without a capture); a mouse press whose handler opened a menu or a dialog no longer leaves later
  touch and pen presses secondary once the menu or dialog has closed; a mouse `Cancel` or a reset
  frees a consumed mouse press; and an embedded application must end every contact, and every handled mouse `Down`,
  with its `Up` or `Cancel` (a `Down` or `Cancel` for that id, `Detach` or a reset recovers a host whose contact never
  ended). The mouse wheel, touchpad, menu popups and non-client pointer messages
  are unchanged. API
  revision 6 source break: `PointerEvent::device` becomes `PointerEvent::pointer` (`PointerDetails`,
  `DXUI_HAS_POINTER_DETAILS`), so embedded dispatch carries pointer identity and kind and routes up to 10 contacts by
  id. Proven through a private pointer seam with synthetic messages (no injected input); real digitizer pressure, palm
  cancellation, long-press timing and touch on an open menu on hardware remain manual checks.
- Added animated assignment (performance and motion plan W5.2), library-internal: a control declares an animated field
  (`Detail::AnimatedFloat`, 32 bytes, or `Detail::AnimatedColor`, 144 bytes) where it would declare the plain value,
  assigns it with `Detail::AssignAnimated` (an equal target is no change and keeps the motion's velocity; a non-finite one
  changes nothing at rest and lands a moving field; a changed one retargets it, routes one paint and asks the host for its
  frames through the unseen-motion schedule, never a layout) and advances all its animated fields with one
  `Detail::AdvanceAnimated` call in its `Tick`, which repaints once per frame while they move (no accessibility geometry
  mark) and nothing once they land; a field moving into a looping or `steps` token restarts that curve from where it is,
  and a `steps` field asks for a tick only at its jumps (the earliest of a control's jumps kept), tagged and held while
  unseen on a class that states its motion, where a held control still wakes once to land a finite field beside a looping
  one. Each field keeps its landing instant, so a frame of a moving field runs no spring settle solve. A stated class
  folds its fields into its motion with `Detail::StateAnimatedMotion`, and a field never stalls when its control moves to
  another host (one whose clock is behind asks for the next frame, which lands it). A control without an animated field
  pays nothing.
  Animated colors move as four premultiplied channels, so a fade from or to transparency shows no dark fringe, and a pair
  whose sRGB midpoint lies more than the new token `motion.color.perceptualThreshold` (deltaE_OK 0.02) from its OKLab
  midpoint moves in OKLab; the space is chosen when a color starts from rest (a second retarget at that instant chooses it
  again for the rest color and the last target) and kept while it moves, a retarget in flight keeps the color and its rate
  of change continuous, a looping or steps token moves the color as a whole, and a frame of a moving color solves no spring
  settle bound. Under reduced motion an assignment lands at once. No control uses it yet (W5.4), `BlendColor` and its
  static derivations are unchanged, and no public API changed.
  - Validation: the Animation suite's animated-assignment tests (OKLab against Ottosson's published matrices to 2e-4;
    every W5.4 color pair in Light, Dark and High Contrast against the threshold; exact premultiplied fades, retargeted in
    flight and next to alpha 0, in OKLab near alpha 0 and with a hue change in flight; continuous retargets for springs,
    timed curves and translucent colors; same-instant retargets; loops and steps as a whole, for colors and for scalars
    entering them in flight; non-finite targets; 0 invalidations for a no-op; one paint per frame and no layout; no settle
    solve per frame; reduced motion; steps deadlines on a plain and a stated class, two steps fields on one control, a
    loop beside a finite field while unseen; host moves on both hosts and inside routing, to a host whose clock is behind
    with nothing else asking for a tick; several animated brushes in one
    paint and their overflow) and the Embedded suite's zero-allocation gate over FX11's schedule with painting, and its
    check that an animated frame adds no accessibility mark.
- Added the private motion core (performance and motion plan W5.1): `Detail::MotionValue` animates one scalar as a spring
  in its three damping regimes or as a timed CSS curve (`cubic-bezier`, `steps` with every jump mode, repeat and
  alternate), with C1-continuous retargeting (a timed retarget blends through a cubic Hermite segment whose carried
  velocity is limited to `|v0 T| <= 3 |target - x0|`, so it never passes its target), in-flight token and spec changes
  that continue from the current value and velocity (a velocity handed from a timed curve to a spring is limited to
  `omega |target - x0|`), delays, stagger and a four-segment `Detail::MotionSequence`. Two changes at one instant give
  exactly what the last one alone gives from the state before the first, whatever their kinds (the value keeps that state's
  velocity before any limit, and whether it came from a timed curve, within its 24 bytes), except that a last change back
  to the motion before the first continues from that instant's state instead of resuming it. Values
  are pure functions of microseconds on the host's animation clock, land at the last instant they leave the settle
  tolerance (an exact bound, not a closed-form estimate) and then need no frame, wake only at the jumps of a `steps`
  curve, snap to their last finite target on non-finite input (a spring between very large finite values still samples
  finite values), and land at once under reduced motion through
  `MotionPolicy`. Design-system tokens gain a `motion` group (`spring.micro`,
  `spring.control`, `spring.spatial`, `curve.page`, `curve.fade`, `curve.loop`, `curve.blink`, `stagger`) and the
  guideline a motion section. `EvaluateEasing` now uses the core's Newton solver in place of the 14-step bisection; its
  results change by at most 2e-4. No control uses the core yet (W5.4), and no public API changed.
  - Validation: the Animation suite's motion tests (retarget |dx'| = 0 read on both sides of the instant, the timed
    velocity limit and its overshoot bound, the timed-to-spring limit in the first microseconds of `curve.page`, in-flight
    spec changes, same-instant pairs of every change kind where the limits bite, `Restart`, `RetargetUnlanded` and
    `SampleUnlanded`, a settle bound checked by a dense sweep in every damping regime and within 20 microseconds of the last
    crossing for the spring tokens, 30/60/144/240 Hz samples within 1e-5,
    landing within t_s plus one frame, non-finite input, zero ticks after settling and under reduced motion on an embedded
    host) and the Embedded suite's zero-allocation gate over FX11's schedule.
- Add the borrowed work scheduler (W10.2, `DXUI_HAS_WORK_SCHEDULER`): an application lends `DxUi::IWorkScheduler` to a
  host with `ControlHost::SetWorkScheduler`, exactly as it lends the device. A `RichTextEditor` then runs the first slice
  of each request (its parse's and build's `Begin` and one cooperative budget) on the owner thread as before, also when the
  request begins while an earlier one is away, and hands only what that slice leaves of its Markdown parse and semantic
  build to `DxUi::WorkItem`s: a one-character edit submits nothing, a larger request takes one round trip for its parse
  and one for its build. Results are published at the next preparation on the owner thread, only for the current request;
  an edit withdraws, takes back or cancels an outstanding item. Content preparation still creates no thread, timer or wait
  of its own. Waiting holds the whole host's frame: while an item is away the host presents no new frame (a window host
  does not paint, an embedded view's `Prepare` returns `S_FALSE`) for as long as the scheduler takes, while the last frame
  stays, text and keyboard input stay open and edits are accepted; an item never completed holds the frame until the
  scheduler is replaced or removed, or an edit withdraws it with a request that fits its owner slice. The view requests no turn while it waits; the completion asks for one as that host's
  cooperative continuation does (an embedded view's `requestPreparation`; a window host's continuation frame, with its
  whole repaint and undeclared UI Automation invalidation). An embedded view also cancels a gesture captured over the
  waiting editor. `PrepareInteraction` no longer closes text input for pending or waiting content, with or without a
  scheduler, which restores the behaviour from before pull request 388. `SetWorkScheduler` is refused off the owner thread
  once the host has one, may be called inside `Submit`, and resumes the Source view too. Disclosure states are dropped
  when a running item's parser is replaced by a fresh one and no adoption succeeds on it (at a preparation start, or a
  refused adoption of a read-only snapshot's syntax). The parser, builder and the application objects they
  share are released on the owner thread, never on the scheduler's. DirectWrite text layout, painting and UI Automation
  stay on the owner thread, and image decoding stays the application's. New counters `rich.scheduledWorkItems`,
  `rich.imageDecodes`, `rich.markdownAdvances` and `rich.semanticAdvances`. `DxUi.EmbeddedTests.exe
  --test-borrowed-scheduler` gates FX8 (at most one owner parse step and build step per request, 0 pixel differences
  against cooperative preparation, no extra repaints or invalidations, no thread or pool work from the library), a truly
  concurrent item, stale and cancelled results, edits in the middle of a request, teardown with items outstanding,
  misbehaving, replaced and re-entrant schedulers, an editor moved between hosts, heading demotion and every completion
  order. `ControlHost` gains two private data members.
- Adopt the shared CI engine revision used by Project release. DxUi qualification retains its internal SDK artifacts and consumer smoke checks.
- Improve long cyclic Mermaid routing, keep branch labels clear of other lines, and straighten eligible outer links in dense joins.
- Give short Mermaid feedback arrows clear local routes and separate ports. Use straight returns where the attachments align.
- Preserve the sibling task join during rapid Backspace, add native mixed-math geometry and ink coverage, and plan shorter Mermaid feedback routes.
- Render a complete RichMarkdown line such as `$$x$$` as a native display equation. Preserve exact source for F2 editing and keep double-dollar prose, escaped delimiters, and code literal.
- Paste a rectangular block of tab-separated text at a table cell in Rich view. The whole block uses one undo step, and an invalid or oversized block leaves the table intact.
- Keep closing hashes and Setext underlines with their headings when Enter starts the next line. Enter or Backspace on an empty graphical heading restores an ordinary paragraph in one undo step.
- Give Mermaid feedback arrows distinct ports, align adjacent decision branches, and draw self-loops next to their node. Route forward skips through clear corridors and use rounded turns and bridges to make dense crossings easier to trace.
- Remove emptied inline wrappers during repeated Backspace or Delete before layout catches up, and let hosts remember the selection and scroll from a successful heading-link jump.
- Select a rectangular table range with the pointer or keyboard, including wrapped, empty and padded cells. Apply matching TSV or clear the selected contents in one undoable edit.
- Make the occluded-present regression supply the retirement signal explicitly and verify that the pacer absorbs exactly one excess unit.
- Route unobstructed Mermaid flowchart links straight through their group and avoid unnecessary bends on forward connections when the interior lane has clearance.
- Straighten unobstructed flowchart links and separate dense crossings and labels. Draw compact state terminals, date ticks for Gantt charts, and rounded Markdown task checkboxes. Expose unclipped semantic element placement for the RedTilde diagram viewer.
- Fixed Rich view Backspace at the start of a heading when a preceding title deletion is still preparing.
  The edit removes the owned heading syntax in one undo step and preserves adjacent content and the caret.
- Fit admitted Mermaid diagrams into narrow text columns, shorten clear flowchart routes and round plain connectors, and record a native diagram for transparent SVG and PNG output.
- Fix two qualification regressions discovered after PR #388 (`Qualify main Release` run `47547453277`):
  - Keep `NativeTextStoreTarget::_activeEdit` engaged via `ActiveEditTransaction::ClearStaged()` when `ApplySharedState` or `FinishComposition` drops a stale composition after an external document replacement, so subsequent compositions in the same TSF write lock stay staged instead of bypassing `EndEdit` (`TestNativeTextStoreStaleSameLockCompositionCannotReplaceExternalText`).
  - Update `Tests/Embedded/Embedded.Tests.InteractionLayout.h` (`DXUI-SM-02` readiness test) to click at `(120.0f, 70.0f)` past the typed text end and strictly left of `TextField`'s right-edge clear button.
- Harden internal state machines and lifetime safety across DxUi runtime, controls, and SDK staging with zero public API, ABI, or control `sizeof` changes (`Specs/Plans/WIP/ExplicitStateMachines_2026-11-10.md` Slices `S0`–`S3`):
  - **SDK staging (`S0`)**: Add bounded sharing-violation retry and incomplete temp/staging cleanup on failure in `Tools/SdkLibraryInputs.psm1` with regression coverage in `Tools/tests/Test-SdkLibraryInputs.ps1`.
  - **Runtime, text-service, rich-text, animation & menu state machines (`S1`)**: Replace ad-hoc boolean flags in `EmbeddedHost::State` (`SurfaceReadiness` Option A keeping keyboard continuation on `LayoutPreparedStale` while gating pointer/snapshot/TSF/UIA on `Coherent`, `PrepareCallPhase`, `WakeSchedule`), `AnimationDispatcher` (`TickClockEpoch`, `RunState`), `ClientTextStoreTarget` (`EditLockState`), `NativeTextStoreTarget`, `RichTextEditor::State` (`PreparationRejections`, `CodeInkPreparationState`, `PointerGesture` variant), `MenuController`/`MenuPopup` (`SessionPhase`, `ArmedSubmenuTimer`, `SliderStopAnimation`), `SemanticBuilder::Visit::Kind`, and `NativeImagePlacement` (`std::variant`) with headless regression tests.
  - **Control & host interaction state machines (`S2`)**: Decouple `ComboBox` `_pendingLeadSurrogate` from typeahead, unify `TabControl::HeaderGesture` and `Tree` `RowPointerGestureKind` cancellation, reset active drag in `ColorPicker::SetColor`, introduce `TooltipLayer::Mode` (preserving orthogonal outside-dismissal gesture tracking across replacement inspection), `Grid::GridPointerGesture` + `std::optional<bool> _animatedVisibleCells`, `TextField` `PasswordRevealSubcontrolState` + `ConcealedMaskState`, and `ControlHost` (`AnimationSuspendReason`, `FocusGainTurnState`, `PreparationStages`, `TsfSessionState`, `ImeSessionState`) with headless regression tests.
  - **Normative specs & remaining gates (`S3`)**: Reconcile `Specs/Rendering/Rendering_EmbeddedD3D11.md`, `Specs/UI/UI_InputAndAccessibility.md`, and `Specs/UI/UI_ControlsAndLayout.md`; unlocked-desktop capture/present suites (`Embedded`, `WindowHost`, `Rendering`, `Animation`) and user-authorized `-Interactive` runs (`Menu`, `NativeTextInput`, `MenuResources`, `MenuResourceScaling`) remain required before moving the WIP plan to `Specs/Plans/Done/`.
- Archive the DxUi explicit state machines plan (`Specs/Plans/Done/ExplicitStateMachines_2026-11-10.md`) to `Specs/Plans/Done/` after passing hosted `Qualify main Release` across x64 and ARM64 (`regression`, `test-gate`, and `production`) at `eb42721305d1844c8e7658951e50b1389483f8f3` (`https://github.com/RedSalamanders/DxUi/actions/runs/47562591859`), update `Specs/Rendering/Rendering_EmbeddedD3D11.md` and plan indexes, and record the qualification receipt (`Measurements/ExplicitStateMachines_2026-12-05/README.md`).
- Archive the DxUi ecosystem audit remediation plan (`Specs/Plans/Done/EcosystemAuditRemediation_2026-12-01.md`) to `Specs/Plans/Done/` after passing hosted `Qualify main Release` across x64 and ARM64 (`regression`, `test-gate`, and `production`) at `980cc94dbf27a639487e97df48e1169bf4d1d56f` (`https://github.com/RedSalamanders/DxUi/actions/runs/47510441293`), and record the qualification receipt (`Measurements/EcosystemAuditRemediation_2026-12-05/README.md`).
- Fix two qualification test regressions on `main` (`Qualify main Release` run `47397006247`):
  - Update `TestScrollWhileGeometryHeld` in `Tests/Embedded/Embedded.Tests.AccessibilityBuildCost.h` to assert `DeferGeometryOnlyPublication` scroll coalescing (`0` updates inside the 100 ms `kGeometryPublicationIntervalMs` window and `1` incremental publication on settle) instead of the pre-DX-08 immediate scroll expectation.
  - Update `TestPartialPresentDisjointDirtyRectFallbackSkipsSecondRect` in `Tests/Controls/Controls.Tests.PartialPresent.cpp` to assert native `WindowHost` whole-frame fallback (`work.presentsPartial == 0u && work.renders == 1u && work.presents == 1u`) instead of embedded-only `work.paintRegionRects`.
- Remediate DxUi ecosystem audit findings DX-01 through DX-14 while keeping public API 6 signatures compatible:
  - Scope DXGI `MakeWindowAssociation(topLevelHwnd, DXGI_MWA_NO_ALT_ENTER)` to refcounted per-top-level-HWND `IDXGIFactory2` instances, preserving usable chains on recoverable association refusal and routing device-loss HRESULTs to `recoverDeviceLoss` (DX-01).
  - Guard all `GetSolidBrush` acquisitions and checked `DrawPartial` paths in `RichTextEditor::Paint` and audited paint helpers (DX-02), and enforce active paint-tree currency across panel/overlay/batch callbacks (`DX-09`).
  - Document `frame.pixelsPainted` partial-plus-fallback accounting (DX-10), restore `WholeFrame::kShown` / full damage when hidden hosts drop deferred paced frames across `WM_SETREDRAW` or ancestor hiding (DX-11), and verify fatal `FailureCategory::Allocation` once-only probes (DX-12).
  - Fix UIA `TextFieldPasswordRevealButton` `IsOffscreen` to follow clipped snapshot geometry (DX-07), coalesce `Scroll` snapshot geometry diffs for listening UIA clients (DX-08), yield hidden-through-ancestor tooltip scheduling cleanly, and protect `AnimationDispatcher` against re-entrant `Shutdown` plus QPC saturation (DX-03).
  - Bound `RichSourceWindow` `Home`/`End` windows cleanly without altering caret/affinity semantics (DX-04), guard non-finite float setters, verify `MeasureCache` bounded retention, `TextEditHistory` reopen/merge bounds, SVG `CreateSvgDocument` DXGI device-loss propagation, and `Label::Paint` fallbacks while keeping Rich read-only snapshot handshakes separate (DX-05).
  - Disable `Grid` glyph-run prefix truncation for RTL flow and trailing reorderable text (DX-13), replace raw `memcmp` clip-rect comparison with finite-aware equality and verify Markdown lookahead + `ClearCachedResources` counters (DX-14), and clarify SDK test status vs consumer pin support in API 6 upgrade docs (DX-06).
- Correct retained accessibility snapshot byte counts on ARM64. The counter uses the alignment overhead charged by
  the target's standard allocator. The embedded Release regression compares the counter with the bytes released.
- Archived the DxUi #374 closeout after passing native x64 and ARM64 Release regression and SDK qualification.
  The approved performance and physical replays retain their active plans, and the delivery's changelog links
  use source permalinks that survive folding.
- The Embedded heap probe now validates committed capacity in the before, live and freed samples. A region-backed
  allocation can reuse already committed space, as observed on hosted ARM64. The exact live-block counts and the
  post-free commitment bound still apply.
- The interactive menu fixture `FX4` is valid under native frame pacing (W0.4, W3.6). A menu popup's `WM_PAINT` renders
  only while its host holds a frame-latency credit; in Release a keyboard step is shorter than a display frame, so steps
  deferred their paint to a paced frame that a later step rendered, and the determinism gate failed with "a keyboard step
  did not render the popup". The runner now takes the open popup's credit before each keyboard step, outside the step's
  counters, through the new diagnostics seam `DebugWaitForContextMenuPopupFrameCreditForTest`; an open renders on the new
  popup's first credit. Every step renders its popup within its own pump, and a run in which any step deferred a popup
  paint fails as unmeasured. A Menu test covers the seam; the `FX4` receipt is retaken.
- Add the exact-source review and closeout plan for the second performance and motion delivery, including the remaining correctness, native validation, performance and API 6 handoff work.
- Resolve reviewed performance and motion correctness issues in host lifetime, frame pacing, accessibility publication, rich document preparation, popup caches, and Grid and caret painting. Clarify API 6 attachment, migration, and exact pin requirements.
- Fix three accessibility publication defects found in the PR 374 review. A window whose marks went dormant while nobody
  listened now wakes them at its first provider request, so a later change publishes even when that request could not.
  A geometry mark that meets a full array of other marks no longer counts a collapse that freed no slot, and a collapse onto
  an ancestor that already has a mark merges into that mark. `EmbeddedHost::UpdateAccessibility` holds its own reference
  while it publishes, so a model callback that disconnects the view cannot free the target the update still reads. An update
  whose build a callback superseded or disconnected now returns `S_FALSE` and writes nothing: the published snapshot keeps
  its placement, the preparation stays unrecorded, and no event is raised. When the first update fails or is superseded,
  `AttachAccessibility` disconnects only the attachment it registered, so an attachment a callback made in the meantime
  survives. A nested update during the same target's snapshot build returns `S_FALSE` and the outer update owns the publication.
  Coverage includes `TestAccessibilityIncrementalFailedFirstRequestWakesDormantMarks`,
  `TestAccessibilityIncrementalNameMarksDoNotCountACollapse` (Accessibility suite) and the embedded
  `TestEmbeddedUpdateDisconnectedByAModelCallback`, `TestEmbeddedUpdateSupersededByARootReplacement`,
  `TestEmbeddedUpdateReattachedByAModelCallback`, `TestEmbeddedAttachReplacedByAModelCallback` and
  `TestEmbeddedUpdateRefusesSameTargetPublicationDuringAModelCallback`.
- An empty task item followed by a block that interrupts its paragraph (`- [ ] ` then an indented table, a fence, a heading,
  a quote, an HTML block, a rule or a nested list) no longer ends the application with a fatal contract failure when its
  semantic document is built (W7.1). The item's marker was claimed twice, by the task object and by the marker paragraph's
  literal text; that text now starts after the marker, as its inlines do. Released code has the defect: `origin/main` ends
  the process on 360 of 600 documents of the class, `maintenance/api4` on 264. A fresh build also published a map the public
  admission refuses when a CR ended one block's display and an LF started the next (display math, two lone CR line ends and
  an HTML block), fatal with a footnote in the document; the display now shows a run of CRs that ends a block, or that
  another span's LF follows, as transformed LFs. Tests: 1,500 empty-task-item documents and 3,780 seam documents publish,
  pass the public admission and equal a fresh build after an edit; the projection oracle checks every publication with the
  public whole-map admission.
- Text assigned during a preparation pass into a branch the pass has already left is now laid out. Below a root that is
  no intrinsic owner (a plain `Panel` whose rows the application places), an application control's content preparation that
  set the text of a `Label` in an earlier row left that `Label` at its old size: the pass ended prepared, the view asked for
  nothing more, and the `Label` stayed 30.8 DIP wide against 232.8 (or 34.6 high against 17.3) until something else laid its
  row out. This happened with layout scopes off as well, and before they existed. A measure invalidation raised during
  a pass is now never lost: when the walk ends, a visible intrinsic owner still pending takes the host another turn (an embedded
  view asks for another preparation, a window host for another frame), with layout scopes on and off alike. A branch the walk
  reaches later is laid out in the same pass and a hidden one needs no layout, so neither adds a turn: an earlier branch takes
  2 turns, a later one and a hidden one 1, in both passes, as below a `FlexPanel` root already. A callback that assigns again
  on every turn keeps asking for turns under any root, as it did below a `FlexPanel` root. The rule replaces the count of
  deferred assignments that layout scopes kept for this purpose, which added a turn to the later and hidden cases.
  Tests: `TestInvalidationDuringAPassIntoALeftBranchIsLaidOut` (embedded and window host, scopes on and off, one `Label` and
  80 around the assigning row) and `TestCallbackAssigningOnEveryTurnEndsAtTheTurnLimit`.
- An embedded application no longer holds the native device stack of its popups for as long as an `EmbeddedHost` is
  attached: the stack DxUi keeps for the thread's native menus (performance and motion plan W2.4) is released 30 seconds
  after the last native popup or window host of the thread closed. Measured in DxUi (x64 Release, NVIDIA GeForce RTX 5080),
  the kept stack held about 40 to 43 MiB of private bytes, 8.7 MiB of dedicated and 1.6 to 1.8 MiB of non-local video
  memory with no popup shown; the idle release gives it back (40.1 to 40.9 MiB of private bytes, 8.7 and 1.6 MiB of video
  memory returned in three runs). The idle time is an internal constant, not a setting, and no
  API changes. The deadline is one one-shot timer of the thread's native wake source, armed when the last native attachment
  goes while the stack stays kept and cancelled by the next native attachment, `ReleaseRetainedNativeDeviceStack()`, the
  retained-resource drop, the last `EmbeddedHost`'s detach or destruction and thread exit; it is never periodic and arms
  nothing when no stack is kept. Menus closer together than the idle time still create no device (G10); the first menu
  after an idle release creates the stack again (about 101 ms to its first frame on that hardware, window creation
  included, against 5 to 6 ms on a kept stack).
  A thread that dispatches no messages keeps the stack as before. A kept stack whose device was removed is released at the
  deadline at the latest (nothing listens for a device loss while it is idle; earlier wording said "on device loss").
  Tests: `Controls.Tests.SharedDeviceStack.cpp` (WindowHost suite): release after the idle time with 0 D3D11 devices
  alive, 0 devices across eleven sessions closer than the idle time, exactly one after it with the same first frame, no
  release while a native window host is attached or when a popup attaches at the deadline, no callback after any
  cancellation (ASan Debug), one arming per idle period and 0 wakes after it, and the memory returned on hardware.
- A `Tree` row that slides during an expand or collapse animation no longer lays its text out again on every frame
  (performance and motion plan item W6.3, its open clause). A sliding row's text box was the difference of two moved
  positions, which lands on neighbouring floats (28, 27.9999962, 28.0000038) from frame to frame, and the host's
  retained-layout table keys a layout by its box size, so each variant was a new layout. The `Tree` now draws a row's
  label, icon, badge and expander glyph at the row's moved position with the box size it has at rest (an internal
  origin-and-size form of the host text draw; no public API change), and a row that only moves hits its one layout in
  every frame. On `FX11`, x64 Release, an expand now creates 6 layouts (its 6 new rows) at 30, 60, 144 and 240 Hz on both
  hosts, against 16 to 104 before; a collapse creates only the strings that come into view (at most 7, the rows that slide
  up and the chevron's other glyph), against 6 to 97. The frames are pixel-identical to before: `FX11`'s expand and
  collapse sampled at 25 fixture-clock times each, at 100, 125, 150 and 200 %, on the embedded and the window host, differ
  in 0 pixels. No other fixture phase changes its layout work. New tests `TestRetainedTextLayoutsSlidingTreeRowCreatesOneLayoutPerString`
  (Rendering suite), `TestTreeNominalTextBoxDrawsTheSamePixelsOnWindowHost` (Tree suite) and their embedded twins in the
  `Tree` data path gates; `TestFx11TreeExpandCreatesLayoutsOnlyForNewRows` now checks the whole animation, expand and
  collapse, with W9.5's region release on and off. The receipt commands take `DerivedBox` (and `RegionKeep+DerivedBox`)
  to measure the old box through a test seam.
- A native window host gives its video memory back when its own window is minimized or hidden (performance and motion plan
  item W9.2, [hosting](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/docs/hosting.md#video-memory)). Before, a minimized window's swap chain was released by the
  zero-size rule but its destruction was never submitted, so a 1080p window held 18,309,120 B of local video memory while
  minimized or hidden (RTX 5080). Now the host clears its composition visual's content and releases its chain; once no
  native window or popup on the thread presents, it trims DxUi's own device (`ClearResources`, `ClearState` and `Flush`,
  `IDXGIDevice3::Trim`). The minimized window then reads 9,150,464 B: the whole chain is returned, and what stays is the
  device's own floor after its first present (8,921,088 B on that adapter, the same at every window size), so the plan's
  8 MiB minimized line is not met. A real hide holds the frame schedule at once, as a minimize does, and the restore or
  show paints one whole frame. A new composition chain becomes its visual's content only after its first frame is
  presented. Direct2D's caches on a thread's native device are capped at 32 MiB. Additive API:
  `GraphicsDevice::ClearCachedResources()` (a hint an embedded application calls before it trims its own device; DxUi
  never trims, clears or flushes an application's device), `DxUi::QueryNativeVideoMemory` and `DxUi::NativeVideoMemory`;
  `ControlHost` gains one data member. New work counters `memory.swapChainsReleasedUnseen`, `memory.deviceTrims`,
  `memory.direct2dClears` and `memory.immediateContextFlushes`; new WindowHost tests `TestVideoMemory*`; receipt
  `Measurements/PerformanceAndMotion_2026-11-13/W9.2/README.md`. Not built: an idle trim of a shown window, a
  budget-change notification and destroying the device at a minimize. A child host minimized only through its top-level
  window and a redraw-blocked window keep their chains.
  Corrections after review, each shown by a test that fails before the change. A window hidden while another window
  of its thread stayed shown and idle kept its whole swap chain (about 9 MB at 1080p, 0 B returned) until that window
  happened to present: Direct3D destroys a released object only at a flush, the trim that flushes is skipped while
  another window presents, and the flush inside the release runs before the chain is released. The release now
  flushes DxUi's own immediate context after it on every path, with no `ClearState` and no `Trim` where the trim is
  skipped (`TestVideoMemoryUnseenBesideShownWindowsReturnsItsChainOnHardware`: both modes, a minimize and a hide, beside
  one and two shown windows). A hide of a minimized window, a show that leaves it minimized and a minimize, hide,
  show-minimized, restore sequence trimmed and cleared again for nothing; a host that has released now does nothing more
  until it has a swap chain again, and a host without chain and target no longer flushes at a zero-size report
  (`TestVideoMemoryUnseenTransitionsReleaseAndTrimOnce` gives the exact counters of every transition). A composition
  content commit that fails now arms the recovery retry (one frame, doubling to one second), which commits again and
  asks for a frame, instead of waiting for the next present of a window that may stay idle
  (`TestVideoMemoryCompositionCommitFailureRetries`, with the failure injected). A hidden window used to keep its chain,
  so a show after a hide cost nothing; each show now creates a chain and presents a whole frame, measured in the receipt
  (`TestVideoMemoryShowAfterHideCost`) and stated in the contract and in the hosting guide. The test seams of the
  item stand under `DXUI_ENABLE_DIAGNOSTICS` like the library's other seams (that macro is fixed to 1, so they remain
  in every build), and the bare `int` of the diagnosis seam is an enum. `ControlHost` gains a second data member.
  The receipt now bounds the stale first image after a restore of a composition window (its cause is inferred, and
  stated so) and records the non-local video memory while minimized. Two tests keep guarding the item against later
  changes to the window host: `TestVideoMemoryMessageOrdersPresentWholeFrames` (sixteen orders of minimize, hide, show
  and restore messages, both modes, WARP and hardware, each presenting the whole frame of the current state) and
  `TestVideoMemoryIdleWhileUnseen` (an animating window is idle while minimized or hidden and animates again when seen).
  Second corrections. A control whose `Paint` hid or minimized its own window crashed the application: the hide's release
  ran inside the frame and the frame then presented through the released chain (a minimize from `Paint` crashed the same
  way before this item, through the zero-size discard). Nothing a message delivered during a frame does now takes away
  what that frame uses: a release, a discard of the chain, target or device context (a zero size, a detach, a device loss)
  and the target a DPI change lets go are carried out when the frame has ended, a frame that has any of them owed presents
  nothing, a detach keeps the tree being painted until then, and a render asked for during the frame waits for a frame
  of its own; as before, it also abandons a frame drawing an initial root-child batch, which then submits no further
  batch, publishes no capture and presents nothing (`TestAttachedHostNestedCaptureAbortsTheActiveInitialBatch`,
  `TestVideoMemoryHideFromPaintReleasesAfterTheFrame`, `TestVideoMemoryTeardownFromPaintWaitsForTheFrame`: a hide, a minimize, a DPI change, a device loss, a nested paint, a destroy and a presentation-mode change from `Paint`,
  which crashed in ASan Debug or presented a partly drawn frame before). A window hidden beside a shown window that then
  closed kept 573,440 B (HWND) and 704,512 B (composition) above its device's floor, with no trim, against the restated
  256 KiB: the trim its hide skipped is now given once when the last window holding a chain closes (0 and 131,072 B above;
  `TestVideoMemoryUnseenWindowHoldsTheFloorOnHardware`, `TestVideoMemoryOwedTrimGivenWhenTheLastChainCloses`). The commit
  failure seam replaced the result after the real commit had succeeded, so the test's last assertion could not fail; it
  now makes no commit, and the test shows that the window shows nothing of the chain until a commit has succeeded. The
  receipt no longer says the stale first image after a restore is an older frame: it shows the current frame over white.
  `ControlHost` gains four more data members.
- Controls that changed what they show without asking for a repaint now ask for one (performance and motion plan item W4.9,
  [the duty to invalidate](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/Specs/Rendering/Rendering_Win32Host.md#partial-present)). Since a `WindowHost` presents only its paint
  region, such a change stayed on the screen until something repainted that place; before, the next frame was whole and hid it.
  Each is covered on a window host, in both presentation modes on WARP, by a WindowHost suite test that reads the presented
  image after the change and after an unrelated region frame.
  - `Tree` and `Grid`: a `Tree` selected through `RequestSelectVisibleItem` or `RequestAddVisibleItemToSelection` (as a UI
    Automation client or an application selects by row) kept the old highlight, and so did a row taken out of a multiple
    selection with `RequestRemoveVisibleItemFromSelection`. A `Grid` kept the old rows after a row was selected or taken out of
    the selection (`RequestSelectRow`, `RequestRemoveRowSelection` and their UI Automation actions), after `EnsureRowVisible`
    scrolled a row into view, after `ApplyColumnLayout` changed column widths or order, and after a cell's UI Automation
    `ScrollIntoView` scrolled its column into view (`RevealColumn`). Tests:
    `TestInvalidationDutyTreeProgrammaticChangesReachThePresentedImage`,
    `TestInvalidationDutyGridProgrammaticChangesReachThePresentedImage` and
    `TestInvalidationDutyUiAutomationActionsReachThePresentedImage`.
  - `RichTextEditor::SetCodeTokenizer` asks for a frame. It cleared the code colouring at once but asked for no frame, so a
    window host, partial or whole, went on showing the old colouring of code blocks until something else repainted the editor,
    and a new tokenizer's colouring waited the same way. Test:
    `TestInvalidationDutyRichTextEditorCodeTokenizerReachesThePresentedImage`.
  - A `TooltipLayer` placed in a control tree repaints where its tooltip is. The tooltip is drawn at its origin, anywhere in
    the view, but the layer's setters asked for no repaint and its paint extent was its bounds: a tooltip shown, given new text
    or moved with `SetTooltip` did not appear or stayed where it was, and one removed with `Clear` stayed on the screen. While
    it has text its extent is now unbounded, and every method that changes what it draws repaints the tooltip it showed, taken
    before the change, and the one it shows (whole frames): `SetTooltip`, `Clear`, `SetTooltipDelayed` (the shown text moved
    stayed where it was, 5,840 stale pixels; another text that waits for its delay left the shown tooltip on the screen, 2,920
    pixels, which a later `Clear` did not repair), `Inspect` of the same value scrolled, and a hide at its deadline. Its delayed
    show never appeared: nothing armed its deadline, and the layer was hidden while it waited, so its host would not have ticked
    it. It now asks its host for its show and hide deadlines itself and stays visible, painting nothing, while a show waits. A
    call that changes nothing it draws asks for no frame. The host's own tooltip, which the host repaints and ticks, is
    unchanged. Tests: `TestInvalidationDutyTooltipLayerInAControlTreeReachesThePresentedImage` and
    `TestInvalidationDutyTooltipLayerInAControlTreeEveryMethodReachesThePresentedImage`.
  - A call that changes nothing asks for no frame. `Tree::RequestSelectVisibleItem` of the selected item, `Grid::RequestSelectRow`
    of the selected row and `Grid::ApplyColumnLayout` of the grid's own layout each presented a frame (77,749 and 82,728 pixels),
    and `RichTextEditor::SetCodeTokenizer` of the same tokenizer two and prepared the colouring again; now none does, the
    tokenizer when it is none again or the same plain function again (a lambda cannot be compared and still prepares again, as
    `docs/rich-text.md` says). Test: `TestInvalidationDutyUnchangedCallsPresentNoFrame`, which counts the presents of every
    unchanged call of the paths above, both presentation modes.
- Fixed a fatal contract failure when a rendered Markdown document uses lone CR line ends and a block shown as its exact
  source ends with one: a `$$` math fence that is unclosed or not supported (shown as source), any block opened for source
  editing (fenced or indented code, an HTML block, front matter), or a Mermaid diagram that falls back to its source. Opening
  such a document, or the edit that produced such a block, ended the process through the host's fatal diagnostic path. The
  semantic builder ended the block's line with a generated LF after the block's own CR; the two formed one CR LF pair split
  between two display spans, which the semantic map refuses, and the builder treats a refused map as a contract failure. The
  block's own CR now ends its line, as an LF or CR LF document's own line end already does, so the three line-ending forms of a
  document show the same lines with the same spans (W7.1, found by the semantic projection fuzz). The same code is on `main`
  (`0cf18dfb3`, read, not built); `maintenance/api4` has the same separator rule and a map that refuses the split pair (read,
  not built) for its source-editing and diagram-fallback blocks. No DxUi release contains it: the changelog has no released
  section.
- Heap retention is measured (performance and motion plan item W9.5; receipt
  `Measurements/PerformanceAndMotion_2026-11-13/W9.5/README.md`). The measurement changes no product behavior (the correction below does), and DxUi still sets no
  heap policy. Every performance fixture receipt now carries a heap walk in each memory sample (live, listed free,
  free-but-committed, committed and reserved bytes, by size class), taken after the run's resource tracker was swept and
  again before it; like private bytes it is advisory and outside the determinism gate. The test probe
  `Tests/Support/Support.Tests.HeapWalk.h` walks only the heaps whose lock excludes other threads (the process heap and the
  low-fragmentation heaps; `HeapLock` excludes nobody from a heap created with `HEAP_NO_SERIALIZE`), lists the others as
  skipped and in no figure, guards each query, lock, walk and unlock against access faults (a faulted heap is counted, its
  figures dropped, its lock released) and bounds each walk; each sample states the heaps walked, skipped, faulted and
  bounded. In the receipts' processes the three skipped heaps hold 672 B live and 19,664 B free but committed, constant, so
  no growth left the figures. New Embedded tests `TestHeapWalkProbeMeasuresKnownAllocations`,
  `TestHeapWalkWalksOnlyHeapsWhoseLockExcludesOthers` (a fault raised in the walk of a locked heap of the test's own) and
  `TestFx9AndFx3HeapRetentionAfterWarmup`, new WindowHost tests `TestHeapRetentionNativeWindowOnHardware` and `OnWarp`
  (fresh processes; process entry is recorded by the first statement of the test runner). The native window clauses are
  restated by the developer's decision to keep the device while a window is hidden: on an RTX 5080, x64 Release, five fresh
  processes, a second hide ends 0.65-0.92 MB above the first (bound 1 MB, met 5 of 5), and idle is 7.10-8.92 MB above the
  device stack (against the then bound of 8,000,000 B, met 2 of 5), whose own cost, 55.9-57.7 MB on that driver, is
  recorded and not bounded; as first worded (above pre-show, above process entry) they are not met. By the developer's
  decision of 30 November 2026 the gate is judged on the hardware adapter, and by the developer's decision of 2 December
  2026 the idle line is at most 10 MB (10,000,000 B) above the device stack (9 MB from 30 November until then), WARP's
  figures are printed "recorded, not judged" with no verdict, and the three memory figures are printed verdicts that
  fail no test. What fails a test and the receipt commands is a measurement that is not valid: the probe reads nothing
  from a heap it skips (no documented call reads a heap without its serialization; a fixed-size serialized heap holding
  8 MB is in no figure, `TestHeapWalkNamesEveryHeapItSkips`), so every sample and every walk between samples now carries
  the counts of heaps walked, skipped, faulted, bounded and failed, a debugger flag and the identity of the skipped
  heaps, and a run fails when any walk faulted, was bounded or failed, a debugger was attached or the set of skipped
  heaps changed during the run. A fault raised inside a call of `HeapWalk` itself is stated as not covered. Measured
  again on 1 December 2026 with the corrections (RTX 5080, x64 Release, five fresh processes, every run a valid
  measurement): a second hide ends 626,688-753,664 B above the first (met 5 of 5) and idle is 6,991,872-9,207,808 B
  above the device stack (met 3 of 5 against the then bound of 9,000,000 B, 5 of 5 against 10,000,000 B); on WARP,
  recorded, not judged, 10.4-11.6 MB idle. Releasing a bare device returns about 43 MB, 53 % of its cost, and what stays
  grows from one cycle to the next (receipt, "Releasing the device: measured, not built"). The W9.1 statement that
  hiding a Grid returns about 3 KB was an unswept probe: swept, hiding returns what the cells cost.
  - A long scrolling session no longer grows the host text-layout table to its ceiling (W9.5). A paint of a region only still
    starts no generation of the table, and now ends one for the strings inside its region: each entry records where its
    string is on screen, and an entry that two region paints in a row painted over without drawing it releases its
    layout; a draw resets the count, a region paint elsewhere leaves it, and a whole paint does what it did. A place is the
    string's ink cut to where a region paint makes the drawing control paint (the `ScrollPanel` viewports and the extents of
    the controls that clip their text, as the cull compares them), so text cut by a `Tree`, a `Grid` or a viewport is never
    released while a neighbour repaints beside it. A draw that shows none of its string's ink (a row in an overscan, a label
    leaving a viewport by less than a pixel) never moves a place: an entry keeps the place where its ink was last on screen;
    one that has none takes the visible part of the control drawing it, rounded outward so a sliver under one pixel still
    counts; and one whose control has no visible part or cannot be placed (a `PageHost` in a transition) is placed nowhere
    and counts an absence at every region paint that does not draw it. An entry keeps up to two places, and a string drawn by
    two controls far apart leaves each place through region paints of that place; only a union of three places or more that
    no single region rectangle encloses still waits for a whole paint. Only a region frame whose drawing succeeded counts, and
    on a window host only one whose present returned `S_OK`. An earlier form of this rule gave such a sliver an empty place
    that no region paint released: a `ScrollPanel` of 4,000 `Label`s scrolled by fractional steps with region paints only
    grew the table in a straight line, to 85-100 entries after 1,500 steps at 96 and 120 DPI and 59-63 at 144 DPI; it now
    holds 11-12 entries at every step (2.6, 7.3 and 13 DIP, half-pixel steps, a session reversing every 37 steps), on the
    embedded host at 96, 120 and 144 DPI and on a window host in both presentation modes. Before, the 10 s `Tree` scroll of `FX9` filled
    the table to 2,048 layouts (about 33 MB) and drew 13,068 strings through `DrawText`, and the next whole paint left
    12.0-17.4 MB of the heap free but committed; now free-but-committed growth after warm-up is -0.12 MB on `FX9` and
    0.37-0.48 MB on `FX3` (RTX 5080, x64 Release, five fresh processes on 1 December 2026, bound 2 MB, met 5 of 5 each;
    20.2 MB on `FX9` with the region release off), the scroll draws nothing through `DrawText` and creates 4,800 layouts
    (3,220 before). WARP still exceeds the bound (`FX9` 7.7-14.4 MB, `FX3` 5.0-10.0 MB) by heap growth
    outside DxUi's allocations. Cost: an `FX11` `Tree` collapse lays out again the 7 strings its expand drew in the `Tree`'s
    overscan (7 layouts at each rate on both hosts; 0 on the window host with the correction off); an expand creates 6 on both hosts.
    Each table entry grows from 88 to 128 B in Release. New counters `text.textLayoutCacheRegionReleases`,
    `text.textLayoutCacheRegionRemisses` and, for the draws that show no ink, `text.textLayoutCachePlaceKept`,
    `text.textLayoutCachePlacedByControl` and `text.textLayoutCachePlacedNowhere` (each test program prints their totals per
    suite as `[W9.5-PLACE]`); tests `TestRetainedTextLayoutsRegionPaintReleasesWhatLeftItsRegion`,
    `TestRetainedTextLayoutsClippedTextStaysWhileANeighbourRepaints` (a scene per text-clipping control: `Tree`, `Grid` cut
    at its edge and by its column, `TextField` scrolled sideways, `ComboBox`, `RichTextEditor`, `TabControl`, nested
    `ScrollPanel`s, a scale, a translation and an application control that clips), `TestRetainedTextLayoutsRowsDrawnOutsideAViewportStayBounded`,
    `TestRetainedTextLayoutsScrolledLabelsStayBoundedAt96Dpi` (and at 120 and 144 DPI, and
    `TestRetainedTextLayoutsReversingScrolledLabelsStayBounded`: 1,500 steps each), `TestRetainedTextLayoutsLongRegionSessionsStayBounded`,
    `TestRetainedTextLayoutsFailedRegionFrameReleasesNothing`, `TestRetainedTextLayoutsStringAtTwoPlacesLeavesByRegionsOfEach`
    and the window-host twins, split by presentation mode or session so that each stays well inside the runner's deadline
    (`TestRetainedTextLayoutsWindowLabelsScrolledBy2Point6DipStayBounded` and the other window `Labels` sessions: 600 steps,
    both presentation modes; `TestRetainedTextLayoutsWindowTreeWheelSessionStaysBoundedOnHwndSwapChain` and the other window
    sessions: 400 steps; `TestRetainedTextLayoutsWindowTextCutByTextControlsStaysOnHwndSwapChain` and the other clipped window
    scenes) (Rendering suite), with the behaviour before through a test seam as the negative control.
- A painting `Grid` keeps, for each single-line cell its last paint drew, the glyph runs captured from the cell's text
  layout instead of the layout (performance and motion plan item W9.4,
  [receipt](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/Measurements/PerformanceAndMotion_2026-11-13/W9.4/README.md),
  [contract](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/Specs/Core/Core_PerformanceAndResources.md#grid-cell-glyph-runs)).
  - Memory: on `FX9`, retained bytes per visible single-line cell fall from 13,091 to 575 B at 1280x720, and from
    12,363 to 471 B at 1080p and at 4K.
  - Pixels: no pixel changes. The runs are drawn with `DrawGlyphRun`, with the layout's baseline snapping and a
    per-primitive clip of its box. They match `DrawTextLayout` exactly on WARP in Latin, right-to-left, CJK,
    combining-mark and fallback-font text, at 96, 144 and 192 DPI, with ClearType and grayscale text. The `Grid`
    gallery tiles are unchanged.
  - Frame work: a scroll frame creates the same text layouts and makes the same draw calls as before. The C++
    allocations grow once, by 54 over a 1,200-frame scroll (119,368 against 119,314), while the Grid's at most 64
    spare run objects first fill; after that a frame allocates none more.
  - Cells that keep their layout and `DrawTextLayout`: a value of more than one line, colour or image fonts,
    underline, strikethrough, inline objects (trimming signs), drawing effects or sideways text. Multiline cells and
    captions over 4,096 units also keep it.
  - The overflow tooltip and `IsFocusedCellClipped` read the width recorded at capture.
  - `EmbeddedStatistics` gains `retainedGlyphRunCells` (`DXUI_HAS_RETAINED_GLYPH_RUN_STATISTICS`); `retainedTextLayouts`
    no longer counts those cells. There are new work counters (`text.gridCellGlyphRunCaptures`,
    `text.gridCellGlyphRunDraws`, `text.gridCellLayoutDraws`) and a test seam,
    `Grid::DebugSetGlyphRunCellsEnabled`.
  - A table entry moved while the table grew no longer stays live: before this fix the table doubled.
  - The G13 per-grid-cell line now counts steady-state retained bytes per visible cell, after a sweep of the fixture
    runner's resource tracker. The old probe sampled the heap unswept, so it counted layouts the tracker kept alive.
    `FX5`'s W9.4 exception is deleted.
  - Validated by the Embedded suite's `GridGlyphRunTests` (`--test-grid-glyph-runs`) and the G13 tests.
  - Not judged: frame CPU, because the machine was busy. The receipt gives the command for a quiet machine.
- A UI Automation snapshot no longer pins old text and no longer keeps an event baseline for a listener that left (performance and motion plan item W9.7,
  [what the library holds](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/Specs/UI/UI_InputAndAccessibility.md#incremental-publication)). A whole build allocated every record in one
  block that lives while any record of it is shared, so a text field's record that a later publication replaced kept the field's old text
  (131,072 B for a 64 Ki-unit field) in the published generation until the next whole build; records that own a text, grid, tree or tab part, a
  shared text buffer or a string of more than 256 units are now allocated on their own and go with the last generation that reads them. An
  embedded view whose desktop has no listening client any more drops the delta owed to the listener that left, and makes its event baseline the
  published generation, at its next provider call or `UpdateAccessibility`; a held provider or text range keeps answering, a returning listener
  hears what changes after it once, and a window host is unchanged. On `FX12`'s 10,000-control form with one client (x64 Release, WARP): a
  non-text record is 376 B (574 B per non-text control all-in, 658 B averaged over the form with its text fields); after one value change all
  generations together are 1.001 times one generation; a 64 Ki-unit field whose text is in the whole build and changes frees its old 131,072 B with
  the generation before it. New test seams `DebugGetAccessibilityHeldGenerationsForTest`, `DebugGetAccessibilityGenerationBytesForTest` and
  `DebugGetAccessibilityGenerationBreakdownForTest`; new Embedded gate `--test-accessibility-residency` and a UI Automation client test of the
  listener cycle.
- Rich documents no longer measure a Subtle table's columns again on every edit or width step: each column's natural
  and minimum width and its widest cell's layout carry from the published geometry when the table's block, source,
  typography, DPI and presentation are unchanged, and a width step lays only the drawn cells again. A table's source is
  compared once per preparation instead of once per cell, in every presentation. On `FX8`'s 200x5 table a one-character
  insert outside the table measured 1,005 cells and compared 6.5 million source units; it now measures none and compares
  at most the table's 6,523 units. New work counters `rich.tableProbeLayouts`, `rich.tableCellLayouts` and
  `rich.tableReuseUnitsCompared`; `FX8` gains the Default-presentation variants `plain` and `plain-full`. The test that
  compares a carried table's drawing with a fresh one no longer depends on when Windows first used a font face, and the
  documentation states every case in which a table is measured again (plan item `W7.5`).
- Added the presentation-mode comparison measurement (performance and motion plan item W0.9, [tests guide](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/Tests/README.md)): `FX5`
  and `FX1`'s text-heavy page run on a `WindowHost` in `HwndSwapChain` and in `CompositionSwapChain`, on WARP and on the default hardware
  adapter, through `DxUi.ControlTests.exe --presentation-modes` and `./performance-presentation.ps1`, which writes
  `Measurements/PerformanceAndMotion_2026-11-13/W0.9/presentation-mode.json` and checks it for all four parts (pixels read from the
  presented image, cost, behaviour, scope) on both adapters. It records differences and recommends no default. The measurement adds
  no product behaviour: `ComplexUiScene` gained `BuildRoot` and `Apply` (the embedded scene is unchanged), the window fixture runner
  gained a public session over its one `WindowInstance` in a chosen mode, and `FX5` has a window form that only the comparison uses.
  A monitor move that changes DPI and a remote session cannot be driven from the test program and are listed as not run with manual
  steps; the DPI case is the host's `WM_DPICHANGED` seam, labelled a simulation. Timing is recorded as not judged on a busy machine; the
  receipt names the command that judges it on a quiet one. Validated by `Tools/tests/Test-PresentationModes.ps1` and the WindowHost
  suite's `TestPresentationMode*` tests on WARP (the hardware case is a capability skip without a hardware adapter).
- A `WindowHost` now paints and presents only its paint region (performance and motion plan item W4.9,
  [Win32 host contract](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/Specs/Rendering/Rendering_Win32Host.md#partial-present)): an attributed invalidation gives the window's
  update region the region's rectangles, `WM_PAINT` folds the update region (what Windows itself damaged included) into the paint
  region, and the frame clears and repaints each rectangle under an aliased clip and passes exactly those rectangles, clamped to the
  back buffer, to `Present1`. The scroll rectangle is not used. The next frame is whole after a new or resized swap chain, a device
  loss, a DPI change, changed text rendering, a show or restore, any present that did not return `S_OK`, any render that drew without
  presenting (except a completed capture, which paints whole itself), and an unattributed or over-half invalidation; a failed `Present1` that is not a device loss keeps its credit
  and repaints whole at once. New work counters: `frame.presentsPartial`, `frame.presentDirtyRects`, `frame.presentPixels` and one
  `frame.wholeFrames...` counter per reason. A drawing whose pixels depend on the paint clip (the shadow passes of `DrawDropShadow` and
  of a popup surface over content, such as a `Solid` `ComboBox` list, and a per-paint backdrop blur) declares it as it draws, and a
  region rectangle that meets it grows to it on both hosts, which closes W4.10's open point on the `Solid` `ComboBox` shadow. The
  frame verifier of the Debug and ASan Debug test programs checks every native region frame before it presents (inside the
  rectangles the whole frame, outside them nothing touched) and keeps the whole frame for a test that reads the presented image.
  `TestFramePacingFailedPresentKeepsTheCredit` provokes its real `DXGI_ERROR_INVALID_CALL` through a new test seam
  (`SetNextPresentRectOutOfBufferForTest`), since the host clamps its rectangles. `ControlHost`'s object layout changes again.
  Validated by the WindowHost suite's `TestPartialPresent*` tests (the buffer history and the native `FX1` gate on WARP and the
  hardware adapter in both presentation modes, the clip at 120, 144 and 168 DPI, the `Solid` shadow) and the embedded
  `TestSolidShadowRegionFramesEqualWholeFrames`; a menu popup's presented image is read after its keyboard highlight moves
  (`TestPartialPresentMenuPopupRowHighlightReachesThePresentedImage`). The scroll rectangle (`FX9` at 120 Hz) is not built
  here and was moved to a later step by the developer on 30 November 2026. Open: the focus-taking `Menu` suites were not run.
  - The frame verifier also checks outside a region frame's rectangles: from the swap chain's buffer history it predicts the
    image the frame will present and requires it to equal the whole frame, so a visible change that no invalidation reported
    (the duty to invalidate, now stated in the contract) fails the test that made it in the first region frame presented
    after it. To know the presented image it reads the back buffer of every whole frame while it is on; over the seven
    receipt suites the Debug test time was 798 s with the verifier and 796 s without, no suite doubling (Control grows most,
    72.5 s against 41.7 s). Negative controls: 576 stale pixels of a cell changed silently, and 36 pixels a control paints
    inside a region rectangle past the extent it declares. A census of the whole Debug list found no missed invalidation
    made by the existing tests; the ones new tests found are fixed in their own change.
  - Past sixteen recorded clip-dependent drawings (four before) a drawing is merged into the extent whose union with it is the
    smallest (`frame.clipDependentMerges`). The image stays right, but frames turn whole: of 40 seeded steps over an 800 x 480
    view, 8 frames were whole with 17 scattered shadows and 4 with 24 (each a drawing a rectangle cut), 36 with 48 (34 of them a
    union of distant drawings taking the region past half the view) and all 40 with 100 or 200 (all of them past half the view)
    (`TestPartialPresentScatteredClipDependentDrawingsMatchWholeFrames...`, which checks the image and prints these figures
    without a rule). A whole-frame requirement
    raised while a frame paints (a nested message pump delivering a show or a DPI change) is kept for the next frame instead of
    being cleared by the frame already running. Contract sentences corrected: a success status other than `S_OK`, which a
    flip-model chain is not expected to return; a whole frame counted once, under its first reason (a `SetWindowPos` hide and
    show counts the buffer reset); the cost of a region frame of k rectangles, k walks of the tree, with figures and "not
    judged: which is faster". Tests: `TestPartialPresentVerifierReportsAVisibleChangeWithoutAnInvalidation`,
    `TestPartialPresentRandomCellSequencesMatchAModel`, `TestPartialPresentTwoHostsOnOneThreadKeepTheirOwnImages`,
    `TestPartialPresentWholeFrameReasonsCountOnce`, `TestPartialPresentManyClipDependentDrawingsKeepRegionFrames`,
    `TestPartialPresentWholeFrameRequirementRaisedDuringAPaintSurvives`, `TestPartialPresentTransparentContentInCompositionMode`
    and `TestPartialPresentScatteredRectanglesWalkTheTreeOncePerRectangle` (WindowHost suite).
  - Both frame verifiers (the window host's and the embedded one) paint a frame that differs again, into a scratch copy of the
    frame, and check it once more. A difference gone after that repaint is a failure with a report of its own naming its two
    known causes (a paint that changes what the next paint draws; a font face and size first used moments before, observed once
    on 30 November 2026 and not reproduced on demand), counted apart from mismatches; both test programs print the count per
    suite and fail on one. Before, it was excused as a transient and the repaint went into the real back buffer, so a control
    whose paint shows its previous value presented the new value with the verifier and the old one without it. A verifier now
    never changes what a frame presents, and its reference paint also drops the whole-frame requirements a `Paint` raises (a
    show delivered by a message pump), as it drops their invalidations and schedule requests: a Debug program presented a whole
    frame there where Release presented a region frame. The outside check no longer reports content animating from the clock
    between its own frames (a `Grid` busy spinner was reported in 9 or 10 of 12 frames elsewhere): the extent of a control whose
    paint reads the clock in the reference paint while it holds a schedule request is skipped for that frame and counted, so a
    missed invalidation inside it is not seen. Tests: `TestPartialPresentVerifierFailsADifferenceGoneAfterOneRepaint` (the
    negative control), `TestPartialPresentVerifierLeavesThePresentedImageAsWithoutIt`,
    `TestPartialPresentWholeFrameRequirementRaisedDuringAReferencePaintIsDropped` and
    `TestPartialPresentVerifierSkipsContentAnimatingFromTheClock`.
- Layout now runs only where something changed (performance and motion plan item W6.3,
  [layout invalidation scopes](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/Specs/UI/UI_ControlsAndLayout.md#layout-invalidation-scopes)). A host preparation pass
  enters only the branches marked as holding layout, content or visual preparation work, and tells a `PageHost` apart by
  its painted-extent kind instead of a type test per control. A layout-affecting property assignment (a `Label`'s text,
  a `FlexPanel`'s gap) re-measures its control under the constraints the current layout consumed from it: when every
  result is unchanged, its ancestors keep their measurements and are not laid out again; otherwise the check moves up one parent at
  a time. A child a `FlexPanel` arranges at `FlexChildOptions::explicitSizeDip` stops propagation. The check is sound and
  bounded: only a child of an exact `FlexPanel` is a cutoff point (below a `FormPanel` an
  application's measure of a `FormField` no longer lets a label edit keep the old label column); each cache slot records
  whether its parent's arrangement or a live parent measure read it, the check re-measures only those (it measured every
  recorded width, 40 against 10 for four widths), least recently used first, and drops every ancestor slot the current
  layout does not use (a check that finds a change ran 110 against 100 calls of the eager pass over ten edits in a chain of
  four `FlexPanel`s, and as many as the eager pass on the measured chains of 1 to 16 now, which is measured, not
  guaranteed: after an application's own measure of the root at another width it makes one measurement more per level of the
  chain, 11, 32, 74 and 158 against 10, 30, 70 and 150 over ten edits for chains of 1, 2, 4 and 8); a slot that answered every maximum no longer stops a flip to wrapping (a `Label`, `Button`,
  `Checkbox` or `TextField` made multiline after a resize kept its single-line bounds); a queued control moved to another
  host keeps the deferral its new host queued (it kept its old width); and a control whose content preparation failed is
  visited by every pass again, so a gesture on it is still cancelled. The failure paths were unsound,
  and they now follow one rule: records are erased before the computation that replaces them, so one that ends without its
  result leaves nothing servable behind. A parent measurement that failed (a child's failure, the application's text budget)
  or was superseded left its oldest slot answering with a size from before a child's edit (a `FlexPanel` measured 20 high
  against 60, 44.6 against 84.6 with `Label`s only); it now drops that slot. After an arrangement that failed (a child's
  failure, or two 40,000-character `Label`s over the 65,536-unit budget), a child's edit was cut off with nothing checked and
  the owner kept the old width (800 against 700); now nothing below an owner whose layout did not succeed is a cutoff point, so
  the edit lays it out again as before W6.3, also for a child the failed arrangement read before it failed and below an
  application owner. The Debug verification also compares every servable
  cache slot and `FlexPanel` content size, sets `FormPanel`'s column memo aside, leaves the pruned pass's bounds in place,
  and fails the native test that produced a mismatch. It no longer cancels a capture the pass without it keeps (a press on a
  control the application moved, then a pass that only prepares content), adds nothing to the host's layout-failure count
  and emits no warning of its own. An owner whose layout failed now excludes only what it places from the comparison, and a
  verified pass counts the owners it excluded; one failed owner anywhere used to leave the whole tree unchecked (a stale
  `Label` elsewhere went unreported: 0 verified, 2 passes not verified). A pass whose whole layout does not complete, or that
  leaves nothing to compare, counts as not verified, printed beside the verified passes. The check runs before
  the next preparation and before any measurement or measure revision is read, so a measurement made right after a
  setter sees the new size; an assignment made during a preparation (an application control's content preparation setting a
  `Label`'s text elsewhere) left the view reporting nothing more to prepare and the `Label` at its old width (30.8 against
  232.8); it is now resolved before the walk enters its next child or when the walk ends, so a branch not yet reached is
  laid out in the same pass and one already left by another turn (the rule of the preparation pass), in as many turns as the
  eager pass (a count of deferred assignments took one more where no owner sits above both controls, 2 against 1); direct
  `InvalidateMeasure` calls, visibility, attachment and detached controls stay eager. The walk and the resolution run
  application code (a `MeasureOverride` the check runs, a content preparation, a size callback) that may change the tree: a
  `MeasureOverride` run by the check before the walk entered a child, clearing the root, had the walk read the freed control
  (a use-after-free under ASan); now nothing of a control is read after such a call before its lifetime is checked, a measure
  revision read resolves without running a check. The Debug
  verification compares again what an intrinsic owner below a failed one places when that owner kept its bounds (a stale
  `Label` in a row below an owner whose whole layout went over the text budget went unreported); what the failed owner places
  itself stays unchecked by it, and the twin scenes against the eager pass check it.
  `FlexPanel::ApplyLayout` checks its siblings once per pass instead of after every child, and a `Label` keeps its
  prepared layout on a position-only move. On `FX12` form-layout a same-size `Label` text change went from 1,205
  preparation visits, 3 ancestor arrangements and 107 arranged children per frame to 1 visit and none (x64 Debug, WARP,
  window host); 1,000
  position-only moves of typed `Label`s on `FX12` typography-120 went from 1,000 text layouts created to 0. New work
  counters `frame.treeVisitsPreparation`, `layout.intrinsicArrangements`, `layout.measureCutoffs` and the Debug
  verification counter `layout.scopeVerifyMismatches` (a whole layout compared after each pruned pass, enabled by
  `DXUI_LAYOUT_VERIFY=1`; `DXUI_LAYOUT_SCOPES=0` turns the scopes off in a Debug test program); `FX12` gains a last
  phase, "move". The incremental-versus-fresh oracle runs a new `layout-scopes` script on both hosts. Open: on `FX11`
  the frames of a `Tree` expand animation still create text layouts after the first (28 at 30 Hz), from the host layout
  table's box key while the rows slide.
- Fixed UI Automation geometry coalescing on a window host whose animation runs on the dispatcher's periodic timer (performance
  and motion plan items W8.2 and W3.6, [contract](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/Specs/UI/UI_InputAndAccessibility.md)): between two periodic ticks the host's
  clock reads the earlier tick's time, so a deferral made between them was dated too early, and a tick 32 ms or more after the
  previous one (a missed timer period, a hitch) counted the layout as settled and published although the field still moved every
  few milliseconds. A second-long move then published 13 to 17 times where the rule allows 12. A deferral that reads a clock still at
  the host's last wake or the dispatcher's last periodic tick is now dated at the host's next wake with a later clock, so the
  settle counts from no earlier than the deferral; such a settle can come up to one wake interval later than 32 ms after the
  deferral, never later than the 100 ms interval's wake. Scroll publications and every publication that is not geometry-only are
  unchanged. `TestAccessibilityIncrementalPacedAnimationCoalescesGeometry` now judges the still, unpaced and paced hosts on the
  test's clock (each publication 100 ms after the previous one or after 32 ms without a move) and only prints its wall-time runs.
  A publication a client's request forces (a root provider request, a query on the owner thread, a query from another thread that asked the owner to publish) is never coalesced and
  is now counted in the new `accessibility.queryPublications`; the test counts those publications apart and does not judge them,
  since a UI Automation client running on the machine can ask the test's window for its provider at any time. Such a
  publication that carried a geometry change now also counts as the host's last geometry publication, so the 100 ms interval
  runs from it and it spends the deferral it published; before, the next move after a client's request could publish less than
  100 ms after it.
- Block-shared Markdown syntax and semantic documents (performance and motion plan item W7.1, API revision 6 as
  widened by the developer on 26 November 2026). The incremental parser now pairs the old nodes of its reparse window with the new
  ones by their index gaps and source start instead of an identity map: on `FX8` a one-character insert inserts no node into an
  identity map (2 before), and identities are assigned as before. Validated by the W7.2 parse-reuse oracle and the `FX8` parse gates
  (`TestFx8ParserInsertKinds`, `TestFx8ParseWorkPerInsert`) and the semantic capacity test. Before the public types change, the
  equality oracles (the parse-reuse AST oracle, the semantic projection oracle and their seeded fuzz) compare revision-5 shapes that a
  test-only helper copies out of the public accessors, so the judgement of equality with a fresh build stays the same code while the
  types and the storage behind them change; the fuzz also checks that a held publication and its parse read the same after the next
  edit, and a new embedded test reads held publications from two other threads while the owner thread edits.
  - API revision 6 source break (W7.1): a `MarkdownSyntax` publication's source and records are read on demand. `Source()` returns a
    `TextSequence` (units, searches and `Slice(first, last, buffer)`, no contiguous view); `Blocks`, `Nodes`, `EmptyLines`, `Lexemes`,
    `Inlines`, `Diagnostics`, `Footnotes` and `FootnoteReferences` return `RecordSequence` values whose records carry revision 5's
    absolute offsets and indices and are returned by value (a pointer kept into the parse, such as the address of a range-for element, is valid only for that iteration); inline values, destinations and titles and footnote labels are
    `std::wstring_view` borrowed from the parse, and nested arrays are sequences; `FootnoteReferenceFor` returns an optional; the
    one-argument `Slice` is replaced by `SliceInBlock(range)` (a range inside one top-level block, a fatal contract failure across
    blocks) and `Slice(range, buffer)` (any range), and `TrySlice` takes a buffer. An out-of-range record or source read is a fatal
    contract failure in every configuration. `SourceSnapshot::MatchesText` gains an overload for a `TextSequence`, and
    `DXUI_HAS_BLOCK_SHARED_SEMANTICS` marks the new headers. Nothing an editor user sees changes; the
    revision-5 equality oracles compare every published value unchanged. See the upgrade guide, "Markdown syntax records read on
    demand".
  - API revision 6 source break (W7.1): a `SemanticDocument` publication's records, display text and spans are read on demand.
    `Elements`, `Paragraphs`, `Headings`, `Navigation`, `Diagnostics`, `Runs` and `SourceRuns` return `RecordSequence` values whose
    records keep revision 5's absolute offsets and indices and are returned by value; `SemanticElement` and `SemanticHeading` are
    aggregates whose `name`, `destination`, `title` and `slug` are `std::wstring_view` borrowed from the publication. `Map()` returns
    a new `SemanticDisplayMap`: the coordinate queries of `SourceDisplayMap` with the same signatures, `SourceLength`,
    `DisplayLength`, `Display()` as a `TextSequence`, `DisplayUnitAt`, `DisplayText(range, buffer)` and `TryDisplayText`, and
    `Spans()` as a sequence; it has no `Source()` (use `Syntax()->Source()`). The standalone `SourceDisplayMap` and the editor's
    element-index calls are unchanged. An out-of-range record, display unit or display range is a fatal contract failure in every
    configuration. The library's export kept pointers to loop elements in five lists; they now keep indices. Nothing an editor
    user sees changes and the revision-5 equality oracles compare every published value unchanged. See
    the upgrade guide, "Semantic document records and display map read on demand".
  - A `SemanticDocument` publication now stores one immutable block of records, display text and spans per top-level syntax
    block behind a two-level index, and shares every unchanged block (and every unchanged leaf of the index) with the publication
    it was built from: an edit builds the edited block and copies no element and no display unit (W7.1). Every value a reader
    gets is unchanged; the revision-5 equality oracles compare every published value with a fresh build, and new tests prove
    that unedited blocks are the previous publication's own and that a held publication keeps its values. The rendered view's
    Backspace, Delete and their word forms read a window of the display text around the caret instead of the whole text.
  - Block-shared Markdown parse storage (W7.1): a parse stores its source and records per top-level block, and the parse after
    an edit reparses only a window of blocks (from the edited block back to one the parser began with nothing open, and on until
    it again has nothing open where an old block began so) and shares every other block, by pointer, with the parse before it;
    a two-level index of block leaves gives each record its absolute position on read. It replaces the incremental parser's
    copy of unchanged blocks: on `FX8` a one-character insert copies no node and only the window's source units, and writes a
    few KiB beyond the blocks it rebuilt (the new `rich.markdownBytesCopied` counter). An edit that changes a link reference
    definition, a footnote label or a footnote reference's spelling parses the whole text again (counted as a full inline
    reparse); an edit of a footnote definition's body that keeps its label is a window parse.
    `RecordSequence` gains a constructor taking the reader's initial state. No value a reader gets changes.
  - Closed W7.1: a keystroke's cost grows with the top-level block that encloses it, not with the document (except the
    whole-text edits named above and the first open), and tests now hold it to the committed bounds on `FX8`
    (a 7,936-unit and a 65,280-unit document; the receipt is `Measurements/PerformanceAndMotion_2026-11-13/W7.1`). On the
    65,280-unit document a one-character insert builds 2 semantic elements (the edited block and the document root; 1,712
    before) and writes 134 display units (53,880 before), copies no element and no display unit, copies at most 12.4 KB into the
    semantic publication and 3.6 KB beyond the Markdown blocks it parses again (6.5 KB for Enter; 24 KiB is the bound of each), and copies at most
    the enclosing block plus the next in source units (at most 196 for a prose insert, against the whole text before), at every one of 100 inserts in the
    prose, the code fence and next to the table, and for Enter. The bounds are committed for `FX8`: a document at the editor's
    cap made of the smallest blocks rewrites 68 to 71 KB of index per insert (71,288 B at most, at the document's end), an
    insert in a list item of `FX8` with a list added copies 201 source units on average and 222 at most against 121 to 160, an edit inside a link reference definition or a
    footnote label parses and builds the whole document, and the first open does too.
  - The incremental parser's pairing of old and new nodes no longer grows with the square of its window (W7.1). It
    bisected the old nodes by source start only while they were in source order and read every old node of the window for
    each new node otherwise, and one ordinary construct, a link reference definition followed by text in the same
    paragraph, put them out of order: a keystroke in a definition of a document of 15,000 one-letter paragraphs read
    112,597,512 old nodes and took 6.8 s (Release), an ordinary keystroke in the last item of a list of 3,001 items 476 ms.
    Such a gap is now indexed by source start over bounded units of work and searched by bisection, which chooses exactly
    the twin the old search chose (compared on 12,656 edits, 0 differences): the same keystrokes read 90,013 and 36,025
    old nodes and take about 38 and 16 ms, as with the nodes in order. The new counter `rich.markdownPairingOldNodesRead`
    counts the pairing's reads, and `rich.identityMapNodes` now counts the entries of that index (0 on every `FX8`
    insert). The counters `rich.markdownNodesCopied` and `rich.markdownInlineLeavesCopied`, which nothing wrote, are
    removed; the tests now compare every block outside a parse's window with the previous parse's by pointer instead.
    The parse oracle runs as five tests with the same seeds and edits, so that none nears the per-test deadline under ASan.
  - Corrections of the semantic half (W7.1). In Release only, an incremental publication could keep stale block identities
    in a shared block (a table followed by a line holding one space, the space deleted: a cell with identity 8 where a fresh
    build gives 9; a builder fed by a second parser: 51 of 202 elements), because Release compared only the top element's
    identity while Debug compared every element and silently rebuilt. A block is now shared only when its node lies at the
    same place of the same stored parse block, in every configuration; Debug's full check only counts and the test programs
    fail on a count; a parse from another parser shares nothing. The counters `rich.semanticElementsCopied` and
    `rich.semanticDisplayUnitsCopied`, which nothing wrote, are removed; the `FX8` gate compares every block outside the edit
    by pointer, and its negative control fails it. A keystroke with layout on the 65,280-unit `FX8` document had become
    slower (Release median 28.2 ms against 18.6 ms before the storage); the readers that paid now read once per publication
    or a stored piece at a time, and the keystroke is 17.9 ms against 17.2 ms (+3.8 %). The projection fuzz runs as 16
    tests plus Release-only seeds. Index and map sizes at the editor's cap are measured: the root is at most 12,936 B (link
    reference definitions, 9,362 blocks), and the map holds 28 % more than its display text and spans.
- Unseen motion (performance and motion plan W3.4): a library control's visual motion that nobody can see costs no frames.
  The frame schedule tags the pure visual motion of the library's own classes (indeterminate `ProgressBar`, `Slider`,
  `ThroughputGraph`, the hover, focus and disclosure transitions of `Button`, `Toggle`, `Checkbox` and `RadioButton`, `Tree`
  chevrons and expansion slides, `Grid` spinners and sort glyph, scrollbar transitions) with the time it settles. While its
  control is hidden or its painted extent misses every `ScrollPanel` viewport above it and the view (the paint region's own
  mapping, independent of the paint-region switch; unknown means seen), a transition is ticked once, at its settle time,
  and a loop not at all; a host whose only motion is unseen leaves its dispatcher and pacer, and an embedded view reports
  `None`. The frame that shows held motion again (a scroll, a reselected tab, the host shown) ticks it first, after layout
  and before paint, so it is never one frame late, and arms the next frame: a native host joins its dispatcher or pacer, an
  embedded preparation calls `requestPreparation`. Motion is computed from its start on the host's clock, so a loop resumes
  in phase and a transition is finished or part way, never restarted: the `ProgressBar` loop's phase, the `ThroughputGraph`
  start and the scrollbar transitions' anchor now come from the clock. The visibility test runs only when a revision that
  can show or hide a control moved (with 1,000 held requests a frame that changes nothing tests none). Inside a `Tree`, a
  turning chevron whose row is collapsed away or scrolled out keeps no frames. Behavior change: the `Button` disclosure
  chevron runs on the host's clock from the state change (its 100 ms per-tick clamp is gone): after a hidden period or a
  pause in ticks it shows where the clock puts it instead of resuming where it stopped; a native stall moves it by at most
  the dispatcher's 50 ms hitch clamp, and an embedded application's clock is the motion clock, so a long delta moves it by
  the whole delta (clamp the deltas you pass for hitch protection). Untagged and unchanged: application controls,
  `PageHost` slides, carets, the rich editor's middle-button scrolling, the menu popup slider, the tooltip layer. New
  counters `tickHeldUnseen`, `tickCatchUps`, `motionSeenRefreshes`, `catchUpLayoutRepeats`; `FX11` gains an `unseen-60hz`
  phase after its existing ones. Each tagged class states its own motion (whether it loops, when its transition in flight
  settles) whenever a `Tick` of it asks for more, so the compatibility whole-tree tick (an anonymous `RequestAnimation()`, an
  embedded root's discovery tick) keeps held motion held, and a tree built and then installed with `SetRoot` holds its unseen
  motion from its first advance; a loop with a transition in flight is still woken once at the transition's settle time, and
  the residue of a landed transition never hides a later transition's deadline. The catch-up of a native host reads its
  window's visibility at the frame, so a host shown again after an ancestor's hide catches up what it shows. A window host
  that cannot be seen (minimized, hidden, hidden through an ancestor, presentation off) holds its motion the same way: the
  first frame it presents after the show shows every loop at the clock's phase and every transition that ended meanwhile
  at its end, instead of the frame of before the hide. An indeterminate `ProgressBar` paused, disabled or stopped keeps the
  phase the clock gives it then, and one put out of motion (reduced motion) while held stops where a seen one stops, at
  the next wake; a bar keeps its phase when re-seeded at an earlier clock, and a loop started before it had a host starts at its first paint; a retargeted scrollbar transition starts
  from where the clock puts it. An embedded view's lone loop shown again shows the phase the application's clock gives,
  unless a baseline is pending. Validation: `Controls.Tests.UnseenMotion.cpp`, `Embedded.Tests.UnseenMotion.h`, the
  `unseen-motion` incremental-versus-fresh script on both hosts with a negative control. Open: application controls cannot
  opt in (no public tag), a window covered by another window counts as seen, carets keep W3.2's rules.
- Changed popup painting and the native device stack of embedded applications (performance and motion plan W2.4).
  - Popup painting: the `ComboBox` list and native menu popups share one surface painter that keeps, per popup, the shadow
    passes' masks and effects, the backdrop layer's rounded clip, the backdrop blurred once into a bitmap, and the glaze and
    shade gradient stops and brushes, instead of creating them on every paint; the backdrop layer is Direct2D's pooled one.
    A steady popup frame makes no effect and runs no blur pass, and a blurred popup or a menu popup draws its shadow from a
    bitmap both passes were rendered into once; only a `Solid` `ComboBox` list over the view's content still runs its two
    shadow passes. Direct2D's blur result depends on the paint clip, so the blur is kept rather than drawn per paint: a frame
    that repaints a region over a blurred popup now equals the whole frame. Pixel change: a blurred popup (`Mica`,
    `MicaAlt`, `Acrylic`) may differ from earlier builds by one level on some pixels; `Solid` popups are unchanged. A popup's
    blurred backdrop is the content captured when it opens (and when a menu popup moves or resizes) and does not follow
    content that changes behind it, until plan item W5.12. Every retained object is keyed by what it was made from and is
    released on device loss or replacement, DPI change and popup close; registry rows `ComboBox._popupSurfaceCache` and
    `MenuPopup.surfaceCache` count and drop it. `TransientSurfaceBackdrop` gains a retained clip and blurred capture and
    `ReleaseRetainedBlur` (additive), which `PaintTransientSurface` uses the same way.
  - One render per menu open: a native host whose first frame `RenderInitialFrameForShow` presented no longer renders it
    again at the show while it is current (`frame.showPaintsValidated`), and `MenuPopup` no longer invalidates its window
    after showing it; the pacer holds nothing after the open.
  - Native device stack (budget G10): while an `EmbeddedHost` is attached on a thread, the thread's native device stack
    (D3D11, DXGI, Direct2D and DirectComposition devices) is kept after its last native host or popup detaches, so each
    later native menu of an embedded-only application opens without creating a device (about 100 ms per menu on the
    hardware measured, for about 40 to 43 MiB of private bytes, 8.7 MiB of dedicated and 1.6 to 1.8 MiB of non-local video
    memory held, measured in DxUi in x64 Release on an RTX 5080). It is released when the
    last such view detaches with no native host attached, at thread exit, by the retained-resource drop
    (registry row `SharedDeviceStack.retained`) and by the new `DxUi::ReleaseRetainedNativeDeviceStack()` (additive).
    Nothing is created early, and the embedded host still creates and uses no device of its own.
- A paced `WindowHost` now dispatches at most one frame-owing pointer move per presented frame without delaying an idle
  window (performance and motion plan item W3.7, [pointer-move pacing](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/Specs/Rendering/Rendering_Win32Host.md#pointer-move-pacing)).
  A move that arrives while the host holds its frame-latency credit and owes no frame is dispatched at once and its frame
  renders at the next `WM_PAINT`. A move that arrives while a frame is in flight waits, merged with later moves, and the
  next paced frame dispatches the latest position before any `Tick`. A second move that arrives before the previous move's
  frame rendered renders that frame first, never from inside a render, a paced frame, a tick wake or another of the
  host's handlers. Every button, wheel, key, capture, focus, activation, menu or size-move loop, hide and minimize message,
  every scheduled wake and every synchronous render whose caller reads the result dispatches a pending move first, so the
  order of events is kept. `WM_SETCURSOR` does not, and the cursor follows the latest point. A held move keeps the hit
  result of its cursor query, so its dispatch reuses that walk unless the point or a revision changed in between (W2.9's one
  walk per pointer event, [pointer hit result](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/Specs/UI/UI_InputAndAccessibility.md#pointer-hit-result)). A pending move always has a
  wake: the pacer's wait, or a posted `WindowHost.PointerMoveFlush` message whose identity makes it inert after a detach
  or destroy. Unpaced and hidden hosts dispatch at once; a stalled compositor dispatches at the first 250 ms wait timeout.
  Keyboard input is not coalesced and the embedded host is unchanged. New work counters (`pointerMoveDispatches`,
  `pointerMovesNoFrame`, `pointerMovesCoalesced`, `pointerMoveOwedRenders`, `pointerFlushesStale`) and a
  trace event, `InputDispatched`, which carries the first and the latest move a dispatch absorbed with their arrival times,
  so input to present is measured from the first. The window performance fixtures now take a frame credit before each
  step's input, so a step's moves are dispatched the same way in every run. Validated on WARP by the WindowHost suite's
  `TestPointerPacing*` tests. The hardware clause (input to present within one refresh interval at p99, at 60 and 144 Hz)
  remains open: run `TestPointerPacingInputToPresentOnHardware` with `DXUI_W37_HARDWARE_GATE=1` in a hardware slot.
- Code blocks (performance and motion plan W7.6): `PreparedLayout::TryVisibleRange` no longer reads a caret box for every
  line before the window where it can show that caret boxes are stacked (a box's top and bottom never decrease from line
  to line). Preparation decides that once per layout: one style, no inline object or script run, and in uniform spacing
  printable ASCII only. Such a layout starts from the sums of its line heights (a hint only: DirectWrite's caret tops are
  not those sums) and finds the first visible line and the first line at or below the window by doubling steps and halving
  over the real caret boxes; any other layout steps from the first line as before. Answers are the stepping scan's at every
  swept boundary (wrapped Latin at multipliers 0, 1.0, 1.15 and 1.65, right-to-left, mixed bidirectional, mixed run sizes,
  fallback fonts, empty lines, trailing newline, layouts of 65,536 and 131,072 units): at most 6 caret reads on layouts of up
  to 500 lines, 16 to 26 on the largest. `PreparedDocumentLayout::TryVisibleRange` does the same per chunk (on FX8's full text,
  at most 34 caret reads against 178 stepping). The plan's "0 `HitTestTextPosition` calls" is not met. The visible-range
  queries of the semantic geometry go through the paint index instead of visiting every box, with identical answers. The line
  numbers and language badges of numbered code fences are layouts shared across fences and edits through a bounded cache
  (4,096 numbers and 256 badges, registered as `RichTextEditor.codeLayoutCache`; an immutable layout shared by the published
  geometry and the one in preparation; the cache holds its one factory and drops everything when it changes): on `FX8` a prose
  insert, Enter, arrow key or character typed in the fence builds none (it built one layout per numbered line, 2,000 on the
  full document, each with a whole `RichText::Document`), a width step builds at most one badge per language, and a changed
  font, size, DPI, gutter width, reading direction or locale builds new layouts, never a stale one. A cache hit spends no
  layout of a turn's budget; a turn stays bounded by its block steps. New counters `caretHitTests`, `codeNumberLayouts` and
  `codeBadgeLayouts`. Not delivered: skipping the clip of a number that fits its gutter (the oracle finds the editor's frame
  one level different in one fence-edge row with the clips left out); every number is still clipped and no skip code ships.
  Validation: `Controls.Tests.RichCodeBlocks.cpp`, the `richCodeBlocks` incremental-versus-fresh script on both hosts,
  `Embedded.Tests.CodeBlocksFx8.h`; receipt `Measurements/PerformanceAndMotion_2026-11-13/W7.6`.
- A caret blink flip now adds only the caret's ink to the paint region (performance and motion plan item W4.7,
  [paint region](https://github.com/RedSalamanders/DxUi/blob/8a3ff628f872c8ef1cc0c42409591fa319182337/Specs/Core/Core_PerformanceAndResources.md#paint-region)). A focused `TextField`, editable `ComboBox` or
  `RichTextEditor` records, each time it paints, the ink rectangle of its caret in its own coordinates, worked out while the
  caret is hidden too; the blink tick adds that rectangle, mapped to the view like a painted extent (scroll offsets,
  viewports, clips), snapped outward to device pixels, in place of the whole control. On the embedded host a frame after a
  flip therefore repaints a few pixels: on `FX1` an editable field's flip wrote 12,388 pixels before (its extent) and now
  writes the caret's ink, and a flip of the 64 Ki-unit multiline field no longer repaints the whole view (480,000 pixels).
  Typing, selection, scrolling, layout and focus changes invalidate as before. A flip falls back to the control's extent
  where the ink is not known (no paint since focus, a rich editor focused on a rendered element, an open `ComboBox`
  popup) and for controls derived from the library editors. The window host still paints whole frames until `W4.9`
  presents the region there. The `FX1` receipts regenerate with fewer pixels per flip frame (`frame.pixelsPainted`) and
  fewer `Paint` executions on the multiline field.
- The `G13` per-control memory line in the performance fixture framework is the restated one (plan section 1, 24 November 2026): at most 912 B per control all-in on the `FX12` 10,000-control form, one limit judged on every fixture instead of 256 B per simple control. `FX5` (627 B per control on WARP, x64 Release) now meets it and loses its exception; the fixtures with few controls (`FX1`, `FX2`, `FX3`, `FX6` to `FX11`, `FX13`, `FX14`) record an exception naming their measured bytes per control and what they share (the host attachment, documents, item lists and models); every `FX12` variant meets it (899 B on the 10,000-control form). The fixture READMEs and the WARP x64 Release receipts under `Measurements/PerformanceAndMotion_2026-11-13/FX*` were regenerated on the committed tree, so each reports the restated line; the hardware receipts of `FX5` and `FX13` and the interactive `FX4` receipt are not re-recorded. Validated by the Embedded suite (x64 Debug and Release), the performance-fixture tooling tests and `validate.ps1`.
- Prepared math and diagrams do less work, and a flowchart edge is now one path (a pixel change on purpose, below). The OpenType MATH data of a font face is shared across geometry generations through the owner thread's cache (fixed storage for eight entries, one per DirectWrite factory and family, each only a weak reference to data the prepared formulas hold, so the thread keeps no factory, collection or font face alive and a thread that prepared nothing holds nothing; replaced when the system font collection changes and dropped by the retained-cache registry as `RichText.mathFontData`), so a formula prepared again reads no font: on `FX8`, whose new phase `formula-insert` types ten characters inside the first formula, the 10 font reads fall to 0 (a prose insert read none before, since the formulas a generation carries lend their data). Which authored colors read on the page colors is decided once per pair of page colors for a colored formula and for a diagram with authored colors, instead of at every paint: the 1,440 relative-luminance evaluations (up to three `std::pow` each) of the 40 prose inserts fall to 0, and a theme change still carries every prepared object. Each flowchart edge's connector is one prepared path stroked with one `DrawGeometry`: the 600 `DrawLine` calls for the 120 edges those inserts draw become 120 draw calls. Pixel change: a dashed edge's pattern now runs on across a bend instead of restarting at each segment, a thick edge is joined at its bends with a bevel join (flat caps; a dotted edge keeps its round dots), whose ink stays inside the ink the segments drew apart at any angle, and an edge of one segment changes a few anti-aliased pixels at its ends; on WARP only pixels a connector paints differ (the four diagram tiles of the gallery's RichTextEditor tiles, 4 to 12 pixels each, and 723 to 2,391 pixels of the flowchart edges tile), while all 150 tiles are identical to the base when connectors are drawn one `DrawLine` per segment, so the font cache, the color decisions and the SVG change move no pixel of any math, flowchart or SVG tile. A preparation rasterizes all its SVG pictures through one private device context (`FX8`, now with two SVG pictures: 2 contexts per step become 1), and the strip size of a large raster is planned at every turn from its pixel count, an estimate of its elements and that turn's whole budget, so a caller that passes a smaller upload budget on a later turn still completes. Painting a colored formula or a diagram allocates nothing, with or without authored colors and on any pair of page colors. New work counters `rich.edgeConnectorDraws`, `rich.edgesDrawn`, `rich.luminanceEvaluations` and `rich.mathFontReads`; the gallery gains the tiles "native C++ colored mathematics", "native C++ flowchart edges" and "SVG picture". Validated by the Embedded suite (`Embedded.Tests.MathDiagramsFx8.h`: the four gate clauses on `FX8`, the font cache following the font collection, the strip plan), the EditorControls and Rendering suites (the incremental-versus-fresh pixel oracle among them), the receipt `Measurements/PerformanceAndMotion_2026-11-13/W7.7` and `validate.ps1`; the `FX8` receipts are re-recorded with the other fixture receipts.
- Tests that asserted the desktop foreground was unchanged now assert the claim about their own window: the host under test never takes the foreground (`GetForegroundWindow() != window`), so another application changing the foreground while a suite runs no longer fails `RichSemanticGeometry`, `WindowHost` (caption hover and logical editor focus), the masked-input IME policy and the fatal-child activation guard; the latest-source, focus and activation-blocker assertions stay as strict as before, and the focus-taking suites are unchanged.
- A UI Automation snapshot build reads each control once and only what it has (performance plan `W8.3`): the walk that counts the records also indexes every mnemonic `Label` by target, so naming an unlabelled field, check box, toggle or slider no longer walks the tree; each library control class records its kind when it is constructed and the accessibility code tests that kind instead of chains of `dynamic_cast`; a `TextField`'s and an editable `ComboBox`'s value and TextPattern text, and the focused control's native text-input cache, are borrowed as the control's shared immutable text instead of copied; and a record is a hot core with separate text, range, grid, tree and tab parts (376 B per record without a part on x64 Release, was 936 B). Rectangles are kept relative to their scroll scope (the content of the nearest `ScrollPanel`) and resolved when read, so a `ScrollPanel` scroll publishes by moving its scope, re-reading no record and sharing every rectangle; a `Grid`'s or `Tree`'s wheel scroll is a declared scroll of that control and no longer builds the whole window. A scroll is published at once, never held by the coalescing of geometry-only publications. On `FX12`'s 10,000-control form with one client a build makes 0 label walks, 0 `dynamic_cast` and 0 text copies (the reads before `W8.3`, kept as a test seam, make 6,000 walks, about 6 x 10^7 casts and 4,000 copies), and `FX3`'s 100 wheel notches publish with no whole build, each re-reading at most the grid's record. A successor finds each control it re-reads down its record's path instead of searching each parent's children, so a layout moving every control of a 10,000-control form publishes incrementally in about half a whole build's time (it took three times as long) and never reads more of the tree than a whole build. A build reads below a hidden control (a tab control's other pages) only when a record's name looks a mnemonic label up, and then finds the same name. The scrollbar gestures of a `ScrollPanel`, a `Grid` and a `Tree` (a page step, a thumb drag) publish as scrolls instead of whole builds, and so does a click on the control that already has the focus. A `PopupLayer`'s content inside a `ScrollPanel` is no longer clipped to the panel's viewport for UI Automation, as it is not when drawn. The snapshot's memory figures count everything a generation holds (they left out its tables and the parts' contents), and reading a record's absent part never allocates. Every incremental publication is still compared field by field with a whole build, rectangles both stored and resolved. A window host still builds the whole window after a handled wheel message. Validated by the Accessibility, Embedded, WindowHost, Control, Rendering, Grid, Tree, ComboBox and TextField suites; receipt in `Measurements/PerformanceAndMotion_2026-11-13/W8.3`.
- Position-independent v0 document chunks and viewport-first preparation (performance and motion plan W7.3):
  `PreparedDocumentLayout` lays every chunk out at its own origin 0 (the private `U+FFFC` origin line and the
  translated uniform-Source baselines are gone) and places it at the double-precision sum of the line heights before
  it, rounded once; carets, hit tests, selection rectangles, visible ranges and drawing add that placement. An unchanged
  chunk is reused wherever it moves, so a height-changing edit no longer rebuilds the document's suffix: on `FX8` Source
  mode an insert or Enter re-lays one chunk (an Enter re-laid 62 to 64 at 65,280 units before; an edited chunk grows to
  2,048 units up to the next unchanged chunk instead of splitting, while chunks keep the 1,024-unit target when nothing
  is reusable). An explicit line-height multiplier outside Source no longer builds one whole-document layout per
  keystroke: it uses the same chunks, spaced with the whole document's largest run size and script flag. Line tops stay
  within 1/64 DIP of the exact sum of line heights below 2^17 DIP; one whole layout's own single-precision accumulation
  drifts from that sum on long documents (1,120 DIP at 65,536 lines), which the old private origin line reproduced and
  chunks no longer do. Pixel change: where that drift moved a glyph baseline across a device-pixel rounding boundary,
  pixels differ from the previous release (6 of 36 viewport pairs of the raster profiles); line pitch and heights are
  unchanged and short documents draw identically. An incremental preparation equals a fresh preparation with the same
  chunking bit for bit and in exact WARP pixels, with a wrong-offset negative control, and each chunk's ink is checked
  at its exact line top. The editor gives its viewport to every preparation advance: chunks meeting it (with one
  viewport of overscan) are laid and published before any off-screen chunk, on a first load, a reflow, a live resize or
  an edit during one. No host frame shows that partial publication yet: both hosts withhold the frame until content
  preparation completes. Every chunk not laid yet stands in as its previous or stale geometry or an estimated
  placeholder (its source units times the known height per unit; on a first load away from the top, one sample layout
  measures line height and wrapping first). A partial publication is made only when a window chunk was laid since the
  last one, and stepping back to the last complete publication's width during a live resize restores it without laying
  a chunk. Until the rest is laid the layout is not current: input that needs geometry, caret and selection, find,
  scrolling, UI Automation and text-service rectangles wait or answer pending, and a reflow keeps the first visible line
  in place. A visible range at a chunk seam follows the placed caret boxes, as the geometry oracle states. A width step
  with the multiplier now lays every chunk (61 at full size) instead of one whole layout. New work counters
  `rich.offscreenChunksLaidFirst`, `rich.viewportPublications` and `rich.estimateSampleLayouts`.
- An embedded view now repaints only what changed. Invalidating a control (`Assign` with `Affects::Paint`, `Invalidate`,
  `RequestInvalidate`, `InvalidateMeasure`), moving it or changing hover adds the control's painted extent, its bounds plus
  how far it paints outside them, to a paint region of at most eight device-pixel rectangles, and `EmbeddedHost::Prepare`
  clears and repaints only those rectangles. Host-level changes, tree changes and anything it cannot attribute still
  repaint the whole surface, as does text that newly escapes its control. Panels skip children whose extent misses the
  area being painted, on both hosts, and a `ScrollPanel` skips a viewport clip that would change nothing. On FX5 a hover
  change paints the two toggles, the sliders just below them, their cards and the root, not 83 controls; a scrolled 10,000-control form paints only the
  rows in view. The window host still paints whole frames (presenting the region is plan item `W4.9`). The prepare-end
  trace event and the `frame.pixelsPainted` counter report the repainted area. No raster tile is built.
  - New public members, additive in API 6: `struct PaintOverhang`, `Control::GetPaintOverhang` (a protected virtual: the
    farthest a control paints outside its bounds in any state: 3 DIP for library controls, and what a
    `PageIndicator` with more pages than fit, a short `Slider` and a `ColorPicker` smaller than its parts draw past their
    bounds) and `Control::DeclarePaintOverhang` (a class outside the library declares that its `Paint` stays within it).
    Controls derived outside the library repaint the whole view and are never skipped until their own constructor
    declares, and nothing below an undeclared control is skipped, so they paint exactly as before, even when they draw their
    children into a command list or another target. Plan item `W4.10`; the receipt is `Measurements/PerformanceAndMotion_2026-11-13/W4.10/`.
  - Correctness is a frame painted whole with regions and culling off. A frame verifier in the Debug and ASan Debug test
    programs repaints every embedded region or culled frame that way and compares it exactly, and the
    incremental-versus-fresh oracle's fresh scene paints with culling off on both hosts (and its native scene now dispatches
    the mouse leave Windows posts after a synthesized move within the step, which under load had decided a hover). Fixed against it: a `TagPicker`
    repaints when hover moves onto or off its inner `ComboBox`; overlay content (a `PopupLayer`'s children) is part of a
    `ScrollPanel`'s extent and is repainted where a scroll moves it from and to; nothing is culled below an undeclared
    control in the overlay pass or below an undeclared `PageHost` page; a `Selector` button declares its 4.5 DIP focus ring;
    the region and the cull snap with an embedded view's own fractional DPI; a `ScrollPanel` keeps its viewport clip once an
    outer viewport made the paint clip fractional (wrong in whole frames too before); and, found by the verifier, a control
    whose content or visual preparation completes (an adopted parsed rich document) adds its extent to the region.
  - Pixel change against frames painted with regions and culling off, and against the commit before `W4.10`: the focus
    ring of a `TabControl`'s selected tab that lies outside the control (one long title, more tabs than fit) is clipped to
    the control's bounds plus 3 DIP, snapped outward to whole device pixels. Every other frame keeps its pixels.
- Changed native presentation (performance and motion plan W3.6): a `WindowHost` now paces its frames to the display.
  Its swap chain, in both presentation modes, has a frame-latency waitable object at latency 1 (`ResizeBuffers` passes
  the same flag), and the host presents only with a credit, one unit of that object, so it never blocks in `Present` and
  never queues a frame behind another. While something animates, a thread-pool wait on the object (the process default
  pool; DxUi starts no thread) posts one paced-frame message per frame, and animation time is the compositor's predicted
  present time (`DCompositionGetStatistics`), with the existing 50 ms hitch clamp, instead of an 8 ms timer; a tick
  that presents nothing keeps its credit and ticks again one refresh period later. `WM_PAINT` without a credit is
  validated and rendered by the next paced frame, so `UpdateWindow` no longer guarantees a presented frame when it
  returns (at most one refresh interval later, in order); `RenderInitialFrameForShow` waits briefly instead, and a
  diagnostic capture no longer presents. A stalled compositor costs one wake per 250 ms while a frame is pending and
  nothing otherwise. Idle hosts arm nothing; hiding, minimizing, detaching or losing the chain cancels and drains the
  wait before the chain is released. The embedded host is unchanged. New work counters (`frame.pacedFrames`,
  `presentsWithoutCredit`, `pacer…`, `wakes.pacedFrame`, `wakes.pacerTimer`) and a `FramePaced` trace event record it.
  No path presents without a credit, so at most one frame queues behind the one shown. Fixed the test-only resource
  lifetime tracker, which held a reference to each window host's back-buffer target bitmap so that every tracked resize
  failed `ResizeBuffers` and recreated the swap chain (the window fixture runner, `FX10` included); that bitmap is now
  counted but not held. Validation: the WindowHost suite's `TestFramePacing…` tests on WARP (0 pacer wakes with nothing armed on FX1 read-only,
  ten skipped presents without deadlock at no more than one wake per refresh period, FX10 presenting only with a credit,
  stale-frame rejection, a stalled compositor, a detach fuzz under ASan). Remaining gate: FX11 at 60 and 144 Hz on
  hardware (`TestFramePacingSampleTimeIsTargetTimeOnHardware`) and the focus-taking menu owner-flood test.
- Fixed `performance-timing.ps1 -Purpose LoadSensitivity`, which rejected every session because it never took the GPU
  engine snapshots the admission rule needs ("the other-process GPU load was not recorded"). A load-sensitivity
  session now reads the `GPU Engine` counters before and after its four runs like every other purpose, so its quiet
  runs are judged on a recorded other-process GPU load (the study's own run and load children are left out by the
  per-instance deltas); its loaded runs stay judged on nothing. The tooling test simulates a load-sensitivity study
  that is admitted with a recorded figure and one that a busy GPU rejects. Validation: `Tools/tests/Test-FrameTiming.ps1`.
- Control object allocation (`src/Foundation/ControlAllocation.cpp`) now costs 16 bytes per control instead of 39 plus the heap's rounding: the default-alignment path of `Control::operator new` keeps a 16-byte `{requested, accounted}` prefix and drops the back-pointer and the 15 bytes of alignment slack, because `HeapAlloc` already returns `MEMORY_ALLOCATION_ALIGNMENT` (16-byte) blocks on x64 and ARM64 (checked at compile time, and a Debug build stops on a misaligned block). `HeapSize` is read only for a block allocated while `Diagnostics::nativeAllocationSink` is set, counted by the new work counter `memory.controlHeapSizeReads`; a block allocated with no sink records `accounted` as 0 and its free is never reported, so a sink installed or removed between a block's allocation and free keeps its live bytes and counts exact. An over-aligned control keeps its 24-byte header and is freed through the aligned `operator delete`. No public type or signature changes. Validated by the new `Foundation.Tests.ControlAllocation.cpp` (exact 16-byte overhead through the accounting, alignment of every kind, a round trip of every overload pair, sink set before, after and toggled, no `HeapSize` without a sink; the overhead check was observed failing on the base first); the `FX12` 10,000-control form measures live tracked bytes per simple control before and after under `Measurements/PerformanceAndMotion_2026-11-13/W9.6`. The `G13` per-control line is still over 256 bytes: moving cold `Control` fields into an optional block (the second half of `W9.6`) stays open.
- `build.ps1 -Projects` (and `test.ps1`, which builds a selected native union) failed with MSB4057 `The target "DxUi:Build" does not exist` whenever a current build existed and the union was built rather than rebuilt: a solution metaproject names the build target of a project after the project alone, so a build now passes `/t:DxUi;DxUi_EmbeddedTests` and only a rebuild passes `DxUi:Rebuild;DxUi_EmbeddedTests:Rebuild`. The name escaping follows MSBuild's solution target rule (`% $ @ ; . ( ) '` become `_`) and lives in one tested helper, `Get-ScopedMSBuildTargetArgument`. Validated by `Tools/tests/Test-ScopedTesting.ps1` and a real second selected build of `DxUi.EmbeddedTests` with 0 warnings.
- Published UI Automation snapshots incrementally (plan W8.2). A generation shares every record, chunk and table its
  changes did not touch: a name, value or focus change re-reads that control's record, a geometry change its subtree's
  records and the bounding rectangles, and everything else is shared with the generation before. On `FX6` with one
  client, 100 `Slider` steps build no whole window and re-read one record each, and the 200 px `Splitter` drag builds
  once, at the release. Every incremental publication of the tests is compared field by field with a whole build, and
  the event diff skips what two generations share, so clients hear the events a whole build raises.
  - `Slider` steps, a `Splitter` preview, `TextField::SetText`, `ProgressBar` values, keyboard focus moves, every
    `SetBounds` and every hit-test change of a control no longer build the whole window; a structure, state or model
    change, or any change the host cannot account for (a hover or animation of another control), still does.
  - A layout that moves more controls than a host keeps marks for (32) collapses their geometry marks onto their common
    parent instead of building the whole window, so a `Splitter` drag that lays out a pane stays incremental. With no
    client interested, a native window is dirtied once per publication and later marks skip the refresh; a client that
    arrives reads the current values and bounds. Marks are cleared when a target is registered, unregistered,
    disconnected or dropped, so a flush owed before a detach no longer silences the next attachment.
  - Geometry-only publications are coalesced: at most one per 100 ms of the host's clock plus one when the layout
    settles, through the host's existing frame schedule (an embedded view reports an animation request due at once). A
    frame moving every control of a 2,000-control form cost about 11 ms to publish with one client; a deferred frame costs
    under 0.01 ms. Name, value, focus, state and structure changes still publish at once. A window host that presents no
    frame (hidden, minimized, presentation turned off, hidden through an ancestor) never holds a deferral, and a UI
    Automation client's query during one asks the window's thread to publish, so its next read is current.
  - A resized `Splitter` publishes its clamped position and range; a moved pane of sliders stays incremental; and a
    `Grid`, `Tree`, `TabControl`, `FlexPanel`, `FormField` or `FormPanel` resize no longer builds the whole window.
  - A name or value change of a control that lays out its own elements (a `TabControl` title, a `Grid`, a `Tree`, a
    `ComboBox`, a masked field) rebuilds the bounding rectangles, which those elements' rectangles follow.
  - Fixed: on a window host, `Control::SetBounds`, scroll offsets and a `ComboBox` popup's placement did not republish UI
    Automation bounding rectangles until another change did; the incremental-versus-fresh oracle no longer exempts it.
  - A window host's publication that only unheard changes led to (made while no client was requested or listening, and
    published by a later query) now becomes the event baseline. This closes the path a review of the client gate
    described; the in-process scenario test passes with and without the rule.
- Add a hardware attribution method that records where a frame's time goes without kernel tracing (`W0.7`).
  `performance-attribution.ps1` runs `FX5`, `FX3` and `FX12` at 1920x1080 and 3840x2160, a full frame and a typical dirty
  frame each, as three fresh processes per case: the frame timing method unchanged (UI-thread CPU and GPU time), a phases
  pass that times the calls the test-only counting wrappers forward (`BeginDraw`, `EndDraw`, `Flush`, every Direct2D draw
  call, DirectWrite layout and format creation) beside the `W0.1` counters, and a sampling pass whose test-process sampler
  attributes the UI thread's instruction pointer to modules (DxUi, `d2d1`, `dwrite`, `d3d11` and the driver, runtime,
  system). `DxUi.ControlTests.exe --present-attribution` measures `Present` on a hardware `WindowHost` of the
  non-activating, off-screen test window. The runner reads the power scheme without switching it, refuses a receipt unless
  High performance is active and the host is quiet, probes kernel sampling once (`wpr`, unelevated) and records the
  refusal, judges every pass with the frame timing method's admission rule (interference with the measuring thread on an isolated
  core, `interference-interim-v2`, by default),
  measures a pass again when it was not admitted or its frames did no work (bounded per pass and in all,
  every attempt recorded), checkpoints after every pass so a later slot resumes with only the missing passes, measures the two
  decision cases alone with `-CaseSet Decision`, and keeps per-frame data in the build tree. GPU engine running time is read in
  `Tests/Support/Support.Tests.GpuEngineTime.h`, per engine instance. Receipt-only, hardware-only variants `FX3@fhd`, `FX3@uhd-192dpi`,
  `FX5@fhd-144dpi` and `FX12@form-layout-10k-uhd` supply the two sizes. No library code changes.
  - Validation: `Tools/tests/Test-FrameAttribution.ps1` (summaries, decision-rule regions, runner admissions with shimmed
    executables, `powercfg`, `wpr` and observer) and the WARP mechanics check `--test-frame-attribution` in the ordinary
    `Embedded` suite. The receipt under `Measurements/PerformanceAndMotion_2026-11-13/W0.7/` was recorded in a quiet slot.
  - The runner writes its receipt, partial, rejected and checkpoint records with LF line endings, as the repository stores
    them, and `Format-FrameAttributionReceipt` (`Tools/FrameAttribution.psm1`) renders a published receipt's tables for the
    item's README. The first receipt, `Measurements/PerformanceAndMotion_2026-11-13/W0.7/attribution.json` (23 November 2026,
    RTX 5080), measures `G5` on `FX12@uhd-192dpi`: 9.5 ms of UI-thread CPU and 11.6 ms of GPU busy time, not met.
  - A published receipt is a library measurement with the SHA-256 of its input sources (`benchmarkInputs`), as the
    repository's measurement check requires; `-StampReceipt` adds them to a receipt published without them, from the clean
    source commit it records, and changes no recorded figure.
- Advance the shared CI engine pin and workflow callers to d8ace293, which archives the completed ecosystem audit.
- Record the ecosystem audit plan for paint and host lifetime, accessible scroll geometry, text shaping, and API 6 producer and receiving qualification.
- Check the repository's member naming configuration and vcpkg baseline in compiler-free PR CI. Use the reviewed restore workflow for vcpkg registry updates.
- Document who trims the graphics device of an embedded view: a view makes one surface per pixel size, a driver may
  keep internal buffers for the surfaces it released, and an application that renders views without presenting calls
  `IDXGIDevice3::Trim` on its own device when it goes idle; DxUi never trims a borrowed device. Text of the hosting
  guide and of the embedded rendering contract only: no code, test or gallery change.
- Report UI Automation `IsOffscreen` for a control that the viewport of an ancestor `ScrollPanel` shows nothing of, in window and embedded hosts; it already had an empty `BoundingRectangle` and read as onscreen. A control the viewport cuts stays onscreen with the rectangle of its visible part. Two Accessibility tests read both properties through the in-process UI Automation client before and after three wheel notches.
- Adopt the shared CI engine revision with the common exact-head candidate admission checks.
- Keep the RedHome convergence links valid across plan archival.
- Align the vcpkg registry, tool and shared CI engine with the reviewed convergence pins.
- Adopt the shared native build profile reference in the root development guidance.
- Added `HOLD` WIP plan `Specs/Plans/WIP/RichTextProofingSupport_2026-11-24.md` (indexed in `Specs/Plans/WIP/README.md`) specifying eight future RichText proofing improvements (`DX-SPELL-1`–`DX-SPELL-8`, including smooth continuous wave rendering for `RichTextDecorationKind::Squiggle`) so consumers such as RedTilde can retire local Markdown prose-masking, viewport decoration-slicing, coordinate hit-test, and multi-fragment replacement adapters and adopt crisp Word-style squiggles after a future API bump; verified with `validate.ps1` and `Tools/Test-Changelog.ps1 -Base origin/main` (plan only, no code implementation started).
- Build: Check private and protected field names and reserved identifiers with the root `.clang-tidy` configuration.
- Match real pointer fixture moves to their cursor queries by client point and hit revision.
- Verify that the slider advances on the dispatcher timeline within the measured logical interval after a stall.
- Enable the common MSVC parallel compilation setting and apply the requested worker count to MSBuild and the compiler.
- Declare the pinned Release optimization targets in the consumer interface and verify the explicit source-project import.
- Share DxUi's Release compiler and linker settings through an explicit native build policy opt-in.
- Select the pinned compiler host in the relocated consumer before MSVC resolves the toolset.
- Use the native MSVC compiler host for DxUi source builds on x64 and ARM64 Windows while preserving explicit overrides.
- Share the existing MSVC family guard through the pinned native build policy.
- Preserve modifiers from the delivered wheel message and its owning window host.
- Use the shared engine's strict build summary check for DxUi builds, SDK smoke tests and paired diagnostic runs.
- Recreate native host graphics resources when a Direct3D driver reports an internal device error.
- Keep Alt+Enter under application control in native HWND swap-chain hosts.
- Build the Windows image path in one reserved string and keep every decode allocation observation in the failure log.
- Use nonthrowing WIL owners for native window graphics and presentation interfaces while retaining their checked HRESULT paths.
- Size the native parity fixture independently of the runner desktop and retry a real pointer delivery inside the same button in the hosted Menu regression.
- Moved the core native suite projects to their canonical paths and preserved executable and paired-build identities.
- Added guarded profile cleanup and a configurable MSBuild worker limit to the root DxUi build.
- Exercise the reviewed CI engine's MSVC setup in the existing tooling fixtures, including direct and nested execution, refusal controls and the pinned benchmark setup path.
- Verify native volume image paths in fatal-child dump checks, including Windows hotpatch modules.
- Advance the reviewed shared CI engine pin and regenerate its eight workflow callers.
- Route Static checks through the compiler-free mode of the root validation command.
- Add a native MSVC code-analysis mode with isolated build outputs.
- Add a root restore command for the pinned DxUi build dependencies.
- Reuse the reviewed shared MSVC setup in paired benchmarks and retain the existing local verification command.
- Adopt the shared hosted MSVC action and pinned formatting and repository policy checks.
- Moved the toolset (`v145`), the Windows SDK (`10.0.26100.0`) and the debug-library choice that selects
  optimization (`UseDebugLibraries`) from the seven project files into `Directory.Build.props`; each project file
  now holds only its own facts (`RedHome` convergence CV-6-04 part 1, register C-11). `Build/NativeBuildPolicy.targets`
  no longer names a consumer: the three triplet properties `RedXeVcpkgTriplet`, `RedPrismVcpkgTriplet` and
  `RSVcpkgTriplet` become one `NativeBuildVcpkgTriplet` that a consumer sets (C-19). DxUi sets none of them, and a
  consumer reads the new text only when it pins this commit or a later one.
  No compiler or linker input changes: an MSBuild evaluation of all seven projects in the six profiles before and
  after shows the same properties read by the build targets and the same metadata on every compile, link, library,
  resource and build-event item.
- Use the shared changelog header while preserving all published release notes.
- Use the pinned shared vcpkg helpers for the native product restore and retain the source consumer interface.
- Validate DxUi skill packages and guidance through the pinned shared CI engine and index every completed plan once.
- Use the pinned shared scoped test planner and run-evidence engine while retaining DxUi's native build, SDK and benchmark attestations.
- The `W4.0` spike of retained command lists closes as a no-go, decided by the developer on 23 November 2026: hosts keep
  running `Paint` for every visible control, and the performance contract now says so and why. Replaying a control's
  recorded `ID2D1CommandList` with `DrawImage` cost 0.85 to 1.07 of painting it on hardware (`Label`, `Button`,
  `CardPanel` at 4K), against the required half, because Direct2D submits every recorded primitive again; FX5 frames were
  not faster, or 7 to 8% slower with every leaf control retained. On the window host `DrawImage` of a list also draws
  ClearType text grayscale. Not drawing an unchanged control costs 0.04 to 0.09 of painting it and a bitmap tile 0.24 to
  0.53, which is what plan item `W4.10` (region invalidation, culling and tiles for effect-heavy content) builds on. No
  library code changes; the prototype, its oracle scripts and its per-control benchmark stay on a branch of their own. The
  receipt is `Measurements/PerformanceAndMotion_2026-11-13/W4.0/`.
- Fixed the intermittent window-host failures of the performance-fixture determinism gate (plan W0.4 test
  infrastructure): a UI Automation client elsewhere on the desktop sent `WM_GETOBJECT` to the fixture window in the
  middle of a step, which published the host's accessibility snapshot early and split the step's one coalesced
  publication in two (`FX10` copied its rich document twice, `FX12` built two snapshots). The window runner now answers
  every message another thread sends to the fixture window with `DefWindowProc`, so the host never sees it, and pins the
  accessibility build gate to a listening client for the run instead of asking `UiaClientsAreListening`. When the gate
  still fails it prints, for the differing step and the one before it, every counter that differs and the window
  messages, fixture ticks, snapshot builds and frame-schedule state that reached the host in one run and not in the
  other. The gallery's 100% tile test now names the tiles and the rectangle in which two captures of one sheet differ,
  writes both crops under `.build/test-artifacts/gallery-determinism`, and reports a hovered menu row or a frame schedule
  still waiting when the sheet is captured.
- A tooltip now wakes its host only at its show and hide deadlines (`W3.3`). Show and hide are deadlines of the host's
  frame schedule, read from the tooltip layer itself, so leaving a waiting mode (pointer leave, replacement, dismissal,
  capture change, inspection, detach) withdraws its deadline, and `TooltipLayer::Tick` returns false: the layer is no
  longer ticked on every frame while a show is pending and for the 5 s a tooltip is shown, and a native host runs no
  periodic timer for it. On `FX14` the tooltip is ticked once at its show and once at its hide deadline and never between
  them, on both hosts; on a native window in real time the tooltip costs 2 timer wakes, both deadline wakes. A host that
  is hidden drops a tooltip still waiting to show; a shown tooltip's hide is held and fires on show. The show delay (the
  user's mouse hover time, clamped to 100-2,500 ms) is read once per host and again on `RefreshTooltipHoverTime()`,
  which a window host calls on `WM_SETTINGCHANGE` and an embedded host's application calls when its window receives one.
  New work counters `tooltipDeadlineTicks` and `tooltipShowsDropped`; `FX14` gains a `hide` phase.
  While a tooltip is pending or shown, hiding, disabling, removing or retitling its target (or hiding an ancestor), and a
  `Grid` or `Tree` data change or a removed tab under the resting pointer, make one wake follow at once that resolves the
  hover again, so a tooltip no longer outlives its target or row for up to 5 s (or, for `Grid` and `Tree`, until the
  pointer moved); with no tooltip these changes cost nothing, and a wake or embedded advance resolves the target only
  when marked or at the tooltip's own deadline. New work counters `tooltipTargetMarks` and `tooltipTargetValidations`.
- Keep `TextField` and editable `ComboBox` undo and redo by bytes (performance and motion plan W9.3). Each step now
  keeps only the units its edit replaced (the span between the old and new texts' common prefix and suffix) with the
  caret, selection and scroll state to restore, instead of a whole copy of the text; the newest step shares the text it
  started from until the next history operation seals it. History is bounded at 64 steps each way, as before, and at
  4 MiB per editor across undo and redo, the newest step's earlier text included, dropping the oldest steps first (undo before redo) and never the step just
  added, so an edit larger than the budget stays undoable while it is the newest. What one undo step is, and the text,
  caret, selection and notifications undo and redo restore, are unchanged: a 700-operation script on each control
  (typing, Backspace and Delete runs, word deletions, cut, paste, replacement, IME commits, previews left in place,
  ComboBox item commits, undo and redo) records the same state after every step as the full-text history did. The FX7
  and FX2 fixtures gain a receipt-only "history" variant of 128 edits on 64 Ki units: 7,234,416 and 7,143,776 bytes of
  history before, 132,080 and 130,336 bytes now (x64 Debug), within G13's 4 MiB text-history line after every edit, undo
  and redo.
- Text field paint (performance and motion plan W2.7). A multiline `TextField` lays its text out once per change of text,
  width, font role or typography and reuses that layout and its line metrics to paint (text, selection, caret), measure
  caret and range geometry, hit-test clicks and drags, scroll by the wheel and move by arrows, Home, End, PageUp and
  PageDown: on the 64 Ki-unit field of fixture FX1 a focused paint, a partial wheel notch and a PageDown create no text
  layout, where they created two, two and five. The fallback line height is measured only when no layout can be made. A
  reused single-line layout no longer clears and copies its text, a focused single-line paint allocates nothing, the
  secure wipe of a layout cache's text copy applies to masked fields only (including the first drop after unmasking), and
  a paint reads the text-input state only while a composition is active, once. Pixels are unchanged.
  Moving a multiline field without resizing it keeps its layout, and masking a field or hiding its revealed password
  releases its layouts of the plaintext at once instead of at the next paint.
- Rich documents reuse prepared objects across edits (performance and motion plan W2.3). Semantic geometry carries each
  prepared formula, diagram, SVG raster and image bitmap of its published generation into the next one by exact content:
  a formula by its source, display mode and font size, a diagram by its graph source, an image by its decoded pixels and
  raster size, each under unchanged options, factories, raster target and resource epochs. Typing outside these objects,
  Enter, arrow keys and width steps (unless they change an SVG's raster size) therefore prepare and upload nothing for
  them; on the rich typing fixture a one-character insert no longer re-uploads 36,864 image bytes and rebuilds 3 formulas,
  1 SVG raster and 2 diagrams. Inserting a block before a formula still carries it. An edit inside an object, a font, DPI,
  locale or direction change, another target or a device replacement prepares the affected objects again. Equal formulas
  and diagrams keep one prepared object each, as a fresh preparation gives them. A deleted object is released when the
  edited geometry is published, a superseded preparation releases only what it built, and the incremental-versus-fresh
  oracle gains a `richObjects` script on both hosts.
- Hosts retain the text layouts of the plain text their controls draw (`DrawCenteredText`, `Button`'s selector chrome,
  `ThroughputGraph` labels, `Tree` rows with a typography override, single-line fields without their own layout) instead
  of laying each string out on every `DrawText` call. One set-associative table per host, keyed by the whole string, its
  format and the exact box, holds the strings of the last paint up to a measured bound of 2,048 entries (DirectWrite keeps
  about 18 KB of heap per retained string); hidden, minimized, detached or device-replaced hosts keep none, and embedded
  views create layouts only in `Prepare`. A hover frame of FX5 now creates no text layout (was 49 per frame inside
  `DrawText`). An equivalence oracle of 1,728 cases at 96 to 192 DPI and the FX5 captures of every host are byte-identical
  to drawing through `DrawText`. Text measurement reads line metrics into a stack buffer, so a `Label` measure makes no C++
  allocation. New work counters `text.textLayoutCacheHits`, `textLayoutCacheMisses`, `textLayoutCacheBypasses`,
  `textLayoutCacheOverflows` and `lineMetricsHeapFallbacks`; registry row `ControlHost._textLayoutCache`; FX5 gains a
  20-frame hover phase.
  A native host in a child window also releases its table at the schedule wake that finds its window or an ancestor no
  longer showing it, and when resized to zero width or height; host text formats are immutable once created (checked in
  Debug builds), and a single-line field's fallback draw retains nothing.
- Incremental Markdown parse reuse (performance and motion plan W7.2): a `MarkdownParser` with a compatible previous
  publication scans block lines, lexemes and inline leaves only from the top-level block enclosing an edit to the next
  stable cut. Imported top-level blocks now bring their inline forests (copied and shifted instead of parsed; every leaf
  is parsed again, counted, when the effective link reference definitions change), the document-level blank lines
  between them, and their identities without an identity map; an unchanged closed front-matter envelope keeps its
  validation result and is itself a reuse cut. The edit window is trimmed of unchanged units a conservative tracked
  range includes, the lexical margins stop at the edit's line, the owned source copy is composed from the previous
  publication plus the edited window instead of flattening the snapshot, and only the window's line breaks are counted.
  String callers get the same reuse from their prefix/suffix correlation. Two defects of the existing closed-root reuse
  are fixed: a block before the edit was reused although the blank line after it ended the document without a line
  break (typed text continued it), and a code or HTML block open at the end of the document lost the full parse's final
  insertion-line decision. Publications are unchanged: a seeded oracle of 22,452 edits in Release compares every
  incremental parse with a fresh parse, field by field. On `FX8` each scan of a one-character insert stays within the
  enclosing block plus the next (inline units per prose insert at 65,280 units: 48,420 before, 134 after) and no insert
  past a front-matter fence validates YAML or TOML. Imported records are still copied with shifted absolute ranges
  (`Nodes()`, `Inlines()`, `Lexemes()` and a contiguous `Source()` stay dense), so the per-edit copy remains
  O(document); removing it needs the public-type change deferred to API revision 6. New work counters:
  `rich.markdownBlockUnitsScanned`, `rich.markdownFrontMatterValidations`, `rich.markdownFrontMatterValidationsReused`,
  `rich.markdownInlineFullReparses`, `rich.markdownInlineLeavesCopied`, `rich.markdownInlineLeavesParsed`,
  `rich.markdownInlineUnitsScanned`, `rich.markdownLexicalUnitsScanned`, `rich.markdownNodesCopied`,
  `rich.markdownParses`, `rich.markdownSourceUnitsCopied`, `rich.markdownSourceUnitsMaterialized`.
  Review follow-up: a top-level block is imported only if, in the previous parse, its first line began fresh (no
  document-level leaf or table row open; recorded per publication); a table whose header was a paragraph's last line, or a paragraph
  left over after reference-definition extraction (a definition followed by a lone `-`), was imported after an edit
  that made it start fresh and gave a different tree, on the tracked and the string path. A block after the edit is also
  imported only if the previous parse had nothing open after it (a following document blank line, or only such lines
  before a next block that began fresh, or the end): a paragraph whose last line later became a table header was
  imported and the line after it parsed with nothing open. Unchanged trivia lines of
  the root partition are copied instead of scanned, and reference extraction and collection reads are counted
  (`rich.markdownRootTriviaUnitsScanned`, `rich.markdownReferenceUnitsRead`): link reference definitions remain a
  whole-document read per edit. The oracle adds directed cases and the independent review's generator as a second
  source of documents.
- Frame schedule review fixes (performance and motion plan W3.1). A native host latched hidden at a wake resumes when it
  is visible again: on `WM_SETREDRAW` TRUE, `WM_WINDOWPOSCHANGED` with `SWP_SHOWWINDOW`, `WM_PAINT` or any schedule change
  made while visible, and a host hidden only through an ancestor (a minimized top-level, a hidden parent) looks once a
  second while it holds requests, so a caret in a child host blinks again after its top-level is restored. A hidden
  control keeps its request without being ticked or waking anything and is ticked again when shown, so a transition
  hidden part-way (a button press, a slider value, a tree expansion) lands; a control moved to another host while
  animating is ticked once there. An embedded view whose schedule empties outside a wake starts its next animation
  afresh (application woken, idle gap not counted). Requests made before `Attach` arm the dispatcher. One wake ticks a
  control at most once and honours cancels made earlier in it. Schedule calls from another thread than the attachment
  owner change nothing and set `ERROR_INVALID_THREAD_ID`. Deadlines and wakes share one monotonic clock, so a caret
  keeps its phase when the periodic timer stops after a hitch. A host detached after its thread's dispatcher was
  destroyed no longer touches it, a timer message seen without a failure host lets the timer be armed again, and a
  `Tick` running a modal loop gets nested wakes refused.
- Host text-format and solid-brush caches evict by last use instead of clearing (plan item W2.8): each entry records the
  host frame (a native render pass or an embedded preparation) that last used it, and above its bound (now 256 formats
  and 256 brushes) a map releases at a frame's start only what neither of the last two frames used; entries in use stay,
  so a working set above the bound never thrashes. Format eviction no longer forces every visible control to prepare
  again: every retained key that kept a raw `IDWriteTextFormat*` (single-line text layouts, the `MenuBar` layout,
  `Tree` badge widths and tooltip overflow) now holds it by `com_ptr`, and the host's `_forceAllVisualPreparation` flag
  is gone (a theme change and a whole-tree cancellation mark every control pending instead). Colors of a transition in
  progress (a `Tree` row fade, `Button`, `Toggle`, `Checkbox` and `RadioButton` hover and focus blends) draw through
  per-frame transition brushes reused with `SetColor`, so the keyed map no longer grows by one brush per animated color;
  the `Selector` button no longer recolors a keyed brush. On `FX12` typography-120 a frame makes 0 forced full
  re-preparations and creates 0 text formats (122 before), and `FX11` Tree fades create 0 brushes after their first
  frame on both hosts, with WARP frame hashes equal before and after. New work counters: `frame.brushColorReuses`,
  `frame.brushEvictions`, `frame.fullVisualPreparations`, `text.formatCacheOverBound`, `text.formatEvictions`;
  `text.formatCacheTrims` now counts trims that evicted a format.
- API revision 6: an embedded view publishes when it next needs the application's clock (`W3.5`).
  `EmbeddedHost::NeedsAnimation()` is removed and `AdvanceAnimation(nowTickMs)` returns an `EmbeddedAnimationRequest`
  instead of a `bool`; the new `GetAnimationRequest()` reads the same request without ticking. A request is `None`,
  `Continuous` (advance every frame) or a `Deadline` whose `dueTickMs` is on the clock the application passes to
  `AdvanceAnimation` (0 when the next advance only takes the baseline after a pause). The clock rules are unchanged, and
  DxUi still owns no timer: an application that sleeps until the request wakes twice per caret blink period, twice per
  tooltip, and never while idle, hidden or after the caret timeout, where one that polls each frame advanced every frame
  while anything waited. The view calls `requestPreparation` when it needs the application sooner than the request it
  last reported. Revision-5 code fails to compile rather than run with a changed meaning; `docs/upgrade.md` maps each
  call, `DXUI_HAS_EMBEDDED_ANIMATION_REQUEST` marks the new headers, and `Tools/ConsumerApi/ConsumerApi.Tests.Revision6.cpp`
  freezes the surface. `ControlHost::RefreshUserSettings()` re-reads every user setting a host keeps (caret blink time,
  caret timeout, mouse hover time) and replaces the unreleased `RefreshCaretBlinkSettings()` and
  `RefreshTooltipHoverTime()`; an application calls it for embedded views and for hosts on child windows, which Windows
  sends no `WM_SETTINGCHANGE`. An advance before the earliest deadline runs no wake. `capabilities.json` lists consumer
  adoption of revision 6 as pending. `EmbeddedCallbacks::nowTickMs`, the application's clock, is required at `Attach`
  (`DXUI_HAS_EMBEDDED_APPLICATION_CLOCK`): a stamp taken between advances (a keystroke, a resting pointer, a transition
  started from input) reads it, so an application that sleeps until its request no longer sees a tooltip shown early, a
  caret flipping right after a keystroke or a transition jumping on its first frame. The view records the request it
  last reported, so a cancellation that leaves a later deadline cannot hide a sooner need from a sleeping application,
  and a deadline beyond the end of the application's clock is reported as `None` instead of making a loop spin.
- Control tests no longer depend on how fast they run (W1.1's recovery-retry test). `DxUi.ControlTests` disables
  window ghosting for its process: its tests paint through `UpdateWindow` without a message loop, and once Windows
  declared a test window hung (five seconds without a message check) and ghosted it, invalidations left no update
  region, so `TestWindowHostRecoveryRetryBacksOffOnTheDeclaredSchedule` failed in x64 ASan Debug at whichever step
  crossed that line (10 of 24 runs before the frame scheduler, 22 of 36 after it). With ghosting disabled it passed 20
  of 20 under ASan; its assertions are unchanged.
- `ComboBox` measures each item's popup text width once and retains it (performance and motion plan W2.2): again only
  after `SetItems` or when the host's typography revision moves (a device replacement). The popup width is the maximum
  over the filtered items, recomputed without measuring when the filter changes; the popup placement is computed once
  per change of its inputs, and paint and hit testing derive rows from it arithmetically. A closed popup is not placed,
  so typing into a closed field measures nothing. On `FX2` (WARP) a first open measures each item once (500, then 100)
  and every hover frame, typed character and repaint of the 100-row popup measures none, from 11,000 to 20,600 text
  layouts per frame before; popup pixels, bounds and rows are unchanged (exact comparison with the previous measurement on
  seeded item sets, the new `combo-popup` incremental-versus-fresh script on both hosts, and the `ComboBox` gallery tiles
  at 100%, 150% and 200%). New work counters `popups.comboBoxItemWidthMeasurements` and `popups.comboBoxPopupLayouts`.
- Changed caret blinking (performance and motion plan W3.2): one caret clock per host now owns the blink of the focused
  `TextField`, editable `ComboBox` and `RichTextEditor`. It follows the user's caret blink time (`GetCaretBlinkTime`;
  `INFINITE` is steady) instead of fixed 530 ms and 500 ms periods, stops blinking with the caret shown after the caret
  timeout (`SPI_GETCARETTIMEOUT`) until input restarts it, and keeps the caret steady under the theme's reduced motion,
  which `TextField` and `ComboBox` previously ignored. A focused read-only `TextField` now shows a steady caret and
  schedules nothing (it used to blink). Input shows the caret at once and restarts the phase; showing a hidden or
  minimized host restarts a focused caret. Each flip is one deadline, so a steady or timed-out caret leaves the frame
  schedule empty. Added `ControlHost::RefreshCaretBlinkSettings()`, which a window host calls on `WM_SETTINGCHANGE`
  and an embedded application calls when its own window receives it, and the test seam
  `ControlHost::DebugSetCaretBlinkSettingsForTest`. On `FX1` the editable caret wakes 10 times in 10 s (was 18) and 0
  times after the timeout, and the read-only caret wakes nothing.
  - Fixed two caret clock defects found in review (W3.2): a focused caret whose host was hidden only through an ancestor
    (a hidden parent, a parent's redraw block) now restarts its blink at the first wake that finds the window visible
    again, instead of firing its held flip from the old anchor and staying steady when the hide outlasted the caret timeout;
    and a focused `TextField`, editable `ComboBox` or `RichTextEditor` that is disabled, or a `RichTextEditor` navigating
    semantic elements with the keyboard, or one with empty bounds, no longer keeps waking and invalidating for a caret it
    does not draw.
- Fixed a fatal failure when a RichMarkdown callout's first paragraph contains inline HTML that the native subset does
  not accept, such as `>[!tip]` followed by a line `<s>`: the literal fallback of that paragraph repeated the header line
  the callout had already shown as its title, giving the header's source two display owners, and the semantic map
  refused it. The literal now starts after the header line, where ordinary text in the body would. Found by the W7.1
  edit fuzz; the defect predates it.
- One way to assign a property (performance and motion plan W2.10). `Control::Assign(field, value, affects[, onStored])`
  stores a property only when it changes (`AssignEquality`: floats exactly with NaN equal to NaN and -0 equal to +0, strings
  by content, pointers by identity, colours and rectangles member by member, optionals, tuples and ranges element by
  element) and then routes the declared `Control::Affects` once: `Hit` moves the pointer hit revision, `Layout` calls
  `InvalidateMeasure`, `Paint` invalidates and the semantic aspects raise one accessibility mutation through the host's
  client gate. 153 public setters of the library's controls now assign through it, and setting any of them again to the
  same value invalidates, measures, moves the hit revision and publishes nothing. Before, 48 of them repainted, relaid
  out, moved the hit revision, republished or re-synchronized their parts on an unchanged value, among them
  `ProgressBar::SetValue`, `Slider::SetMinimum`, the `ThroughputGraph` and `StatusStrip` setters, `StackPanel::SetGap`
  and `ComboBox::SetItems`, which also rebuilt its popup and reset its scroll. Setters whose readers saw stale state now
  route what reads them: `TextField::SetPlaceholder`, `SetCaretColor`, `SetMultiline` and `SetClearButtonEnabled`
  repaint; `TextField::SetReadOnly` and `SetMultiline` and `ComboBox::SetVariant` republish UI Automation;
  `Toggle::SetStateLabels` republishes the name and the `Splitter` limits republish its range; `StackPanel`'s
  orientation, gap, padding and child extents invalidate the measure; `Button::SetPressedVisual` repaints. Accessible
  names, help text, roles and connected-animation keys no longer repaint, and `ComboBox::SetChromeVisible` no longer
  invalidates the measure, since nothing paints or measures them. A control outside the library assigns its own
  properties the same way. `Tools/tests/Test-AssignSetters.ps1` requires every public setter to use `Assign`, register a
  callback or sit on a reviewed allow list of 66 entries with reasons, and the FX5 gate sets every assigning setter
  twice. Work counters add `invalidations`, `measureInvalidations`, `hitRevisionMoves` and accessibility `mutations`.
  Review fixes: a `ScrollPanel` re-clamps its scroll offset when its bounds change (and reports a moved offset), so a resize
  followed by an unchanged `SetContentHeight` no longer leaves the content scrolled past its end. `TabControl::SetTabClosable`
  republishes the tab items, whose rectangles the wider header moves, as it did before `Assign`.
  `SetAccessibleFormProperties` repaints no more than `SetAccessibleName`: it routes a semantic state change. An unchanged
  `ComboBox::SetSelectedIndex` or `ColorPicker::SetColor` deliberately leaves a scrolled popup, an editable selection and a
  part being edited as they are. The assignment gate also runs on a window host, where repainting and publishing are separate,
  with fewer composite exemptions, and the setter inventory rejects a setter that calls `Assign` but stores its property
  itself, and class-scope macros. `NumericStepper::SetLabel` and `SetUnit` arrange their parts only after `Assign`'s routing and a lifetime check again (an embedded measure callback that retired the stepper made `SetUnit` use it after it was freed), `TagPicker`, `TextField` font, read-only and password setters check the lifetime between steps that can run application code, and the setter inventory rejects an `onStored` that goes on after such a step.
- UI Automation text ranges read the published snapshot's text through a view instead of copying the document at every
  call (`W8.4`). Each call pins the snapshot it resolved (`PinnedRangeText`), on whichever thread UI Automation calls it;
  a line request dispatched to the window's thread carries that pin in the request. Composition and conversion-target
  ranges still copy their field's text once when created and now share that copy with their clones, so a held range
  retains one field's text and never a snapshot, and reads it with no copy per call. `ExpandToEnclosingUnit(Word)` finds the
  unit around the position locally instead of scanning every word from offset 0, with the same span at every offset, and
  character expansion walks forward once from the nearest established grapheme boundary instead of reading the element
  three times. A native caret event reads the caret from the host's text-input cache instead of copying the whole
  text-input state; which events are queued and raised is unchanged. On the `FX6` word walk over 64 Ki units, the units
  visited went from 2,098,168 to 1,592 (at most 25 per step, from 64,536) and no provider call copies the document; the
  fixture now also counts document-sized allocations. New tests in `Embedded.Tests.UiaTextProvider.h` compare
  word and character expansion with the replaced scans at every offset of seeded Unicode texts, count copies on the FX6
  walk and on native caret moves with no client, and read through a range after the owner thread published two newer
  snapshots (run under ASan); held composition ranges are shown to release every older snapshot, and rich-editor caret
  moves to copy nothing. A provider path that met a detached window could end in `std::terminate` on allocation failure;
  it now takes the fatal allocation path with its context. Window-thread line requests still copy the live control text (`W8.3`); a real screen
  reader was not run.
- UI Automation client gate (performance and motion plan W8.1): one rule for window hosts and embedded views. A host
  builds its accessibility snapshot on a mutation or update only when a client has requested its provider during this
  attachment, or `UiaClientsAreListening` reports a listener; once requested it stays so for the attachment. Window hosts
  keep their behaviour from before the item. An embedded view that nobody has asked while nobody listens now only records
  each changed `UpdateAccessibility` (calling it every frame builds nothing); its first provider call builds the recorded
  update when the geometry is still prepared, then every changed update builds and raises as before; events are raised
  only from `UpdateAccessibility` (a delta a first request owes a listener is raised by the next update, even an
  unchanged one), and a recorded update no longer walks the tree for its preparation count. A first request that cannot
  build (resized or unprepared view) serves the snapshot built at attachment until the next update. Embedded provider
  requests and GetItem materialization no longer cancel a pointer gesture. UI Automation's advise calls are not used:
  it advises no desktop-scoped subscription and no focus handler (measured, see the contract). Covered by the
  client-gate cases of the Accessibility suite; the cost remains for any host a client has ever asked, and for every host
  while another process on the desktop listens. Narrator and Inspect acceptance remains open.
- Stop scanning a `Tree`'s model on every key and copying every row on every expand or collapse. A tree whose model keeps
  `ITreeModel`'s default `FindVisibleItemById` (which reads each row up to the match) now answers id lookups from an id
  index it owns: each distinct visible id with its first row, 12 bytes per visible row, built by one read of every row
  after a change of the visible rows and released with the model. A model that overrides `FindVisibleItemById` is always
  asked and gets no index, so its memory stays independent of the row count. The index follows `NotifyDataChanged`,
  `SetModel`, `SetDelegate`, the visible row count and the tree's own toggle and drop callbacks; every other change of the
  visible rows must be published with `NotifyDataChanged`, as selection and focus reconciliation already required (the
  contract in `Specs/UI/UI_ControlsAndLayout.md`, "Tree item lookup and model notifications", lists them). Up, Down,
  Home, End, Page Up and Page Down now read only the row that takes the focus, and `SetFocusedItemId` looks its item up
  once. An expand or collapse reads every row once before and after the change, keeps ids for the rows that stay and whole
  records only for the rows a collapse removes, read into place and never copied (before: about `3N + 3N'` records);
  its frames are unchanged. Additive diagnostics: `Tree::DebugSetIdLookup` (`Index`, `Verified`, `Model`),
  `DebugGetIdLookupMismatchCount`, `DebugGetIdIndexRowCount` and `DebugGetExpansionRecords`; private work counters
  `lists.treeItemReads`, `treeModelLookups`, `treeIdIndexBuilds`, `treeExpansionRecords` and `treeExpansionRecordCopies`.
  `FX9` gains a last `tree-keys` phase (24 navigation keys on the focused Tree).
  - Validation: the `Tree` suite runs in the verified lookup mode and requires no difference; seeded models (empty, one
    row, deep and wide, all collapsed, alternating, 10,000 rows, duplicate ids, missing ids) give equal focus, selection,
    scroll and delegate events in Index and Model modes; the FX9 and FX11 gates and the collapse frame hashes
    (`DxUi.EmbeddedTests.exe --test-tree-data-paths`, `--tree-motion-frames`) in x64 Debug, Release and ASan Debug, with
    receipts under `Measurements/PerformanceAndMotion_2026-11-13/W2.6`.
- Added the `DxUi` TraceLogging provider `{89b12dac-c17b-5934-baa0-35b9f94990e6}` (performance and motion plan W0.8):
  input received, frame requested with its reason, prepare begin and end, present (composite in an `EmbeddedHost`) and
  wake by source, each with a host number, per-host input and frame numbers that pair an input with the present that
  shows it, and one `QueryPerformanceCounter` clock. Dormant until a session listens (one branch per event site, no
  allocation, lock or formatting); written on the working thread, with no new thread, timer or window in the embedded
  host; identifiers, counts, sizes, reasons and times only. `Tools/Capture-DxUiTrace.ps1 -Start`/`-Stop` captures and
  decodes a trace with the inbox `logman` and `tracerpt`; the schema is in `docs/performance.md`. Tests prove the
  ComplexUi dirty frame keeps its allocations with and without a listener, one input event per input and one present
  event per present on a scrolled `Grid` with input-to-present per notch, and the same events read back through a
  real-time ETW session. Input-to-present on hardware (`G8`) remains to be measured.
- Hosts now read the user's font smoothing (`SPI_GETFONTSMOOTHING`, `SPI_GETFONTSMOOTHINGTYPE`) explicitly and refresh it
  on `WM_SETTINGCHANGE`: the opaque `HwndSwapChain` keeps Direct2D's ClearType default and draws grayscale text when
  ClearType is off; the composition chain and embedded views stay grayscale. A window host binds its monitor's DirectWrite
  rendering parameters and reads them again on DPI, monitor and font-smoothing changes. The new
  `EmbeddedHost::SetTextRenderingMonitor` lets an application supply the monitor; without it an embedded view binds no
  parameters, as before. Parameters an antialias mode rejects are replaced with a compatible copy. New work counters
  `text.setTextRenderingParams` and `resources.renderingParams`; tests use `DebugSetFontSmoothingForTest` and never
  change the system setting. With an unchanged ClearType setting, FX5 captures in both presentation modes and embedded
  and all gallery sheets are byte-identical to before, and four text tiles in the light and dark themes at 100, 150 and
  200% on WARP are identical to the G1 gallery receipt.
- Add size probes and G13 memory budget lines (performance and motion plan W9.1). Compile-time probes now also hold
  `ThroughputGraphSample` (408 bytes) and the UI Automation record `AccessibilityControlNavigationSnapshot` (936 bytes in
  Release, 1,088 with Debug STL) at their measured sizes, which x64 and ARM64 share. The retained-cache registry gives
  each cache a resident byte count (container storage by capacity, heap strings, bitmap pixels; never DirectWrite or
  Direct2D object storage), and `EmbeddedStatistics` gains `retainedCacheEntries`, `retainedCacheBytes` and
  `largestTextHistoryBytes`, counted by `GetStatistics` in its existing allocation-free walk, with the
  `DXUI_HAS_RETAINED_CACHE_STATISTICS` header capability. Every performance fixture receipt lists the registered caches
  and reports each G13 line (idle private bytes, minimized video memory, bytes per control, bytes per Grid cell, text
  history per editor) as a counter beside its limit; a Grid cell probe hides and shows each Grid and measures, from the
  process heaps, what rebuilding its cell layouts adds (about 21 KB a cell on a hardware adapter; WARP's own heap
  traffic leaves that line unmeasured there) and what hiding returns (285 bytes a cell). FX5 records two lines over budget as named exceptions: about 640 bytes per control (W9.6) and the
  bytes each single-line Grid cell keeps (W9.4); minimized video memory is measured on hardware only (W9.2). Private
  bytes stay advisory.
- Block-incremental semantic projection (performance and motion plan W7.1): a `SemanticBuilder` with a current
  publication builds only the top-level blocks an edit touched and copies the unchanged blocks before and after them,
  shifted: a one-character insert in a 64 Ki-unit document builds the elements and display units of the edited block
  instead of the whole document, but still copies every other element, its strings and the display text (counted as
  `semanticElementsCopied`, `semanticDisplayUnitsCopied` and `semanticBytesCopied`); removing that copy is remaining
  work. The publication equals a fresh build (checked by a seeded edit fuzz and the
  pixel oracle). Footnotes, edited link reference definitions, front matter or abbreviation definitions, admission
  limits a copy could change, scoped source presentation and unpaired syntax rebuild the whole document and count the
  cause. `SourceDisplayMap` no longer keeps a copy of the source or two anchors per source unit: a semantic
  publication's map borrows the syntax source and holds only its display text and spans (plus the source order of its
  primary spans when the projection reorders them); answers are unchanged. Semantic geometry pairs previous layouts
  with new paragraphs without an identity map and compares their input in place before copying it. The parser's
  identity map remains until incremental parse reuse.
- Stop flattening a `RichTextEditor`'s document for text input and editing keys. Text input now carries the editor's
  immutable source revision instead of a copied string: the native host's cache keeps it as the previous state,
  synchronization and the UI Automation text-changed check compare revisions in place, and the TSF store computes its
  prefix/suffix `TS_TEXTCHANGE` from the tracked changed range with the same result as on the whole texts. Contiguous text
  is made only for a reader that needs it (a TSF lock, IMM, a public text-input state), once per revision, and a TSF import
  reads the store's buffer in place and keeps it. In a 64 Ki-unit editor a one-character insert went from about 504 KiB
  copied and 2 whole-document flattens to none, an arrow key likewise, and Backspace, Ctrl+arrow, Ctrl+Backspace, Enter
  and a double-click flatten nothing (word boundaries read a window around the caret; the first line ending comes from
  the line summaries). A TSF lock in a `RichTextEditor` went from up to 9 document-sized allocations to at most one, and a
  composition commit stays one undo step. A native host no longer synchronizes text input a second time after a key or
  character when the control already synchronized the state it shows and the cache already holds every field it would
  store (password reveal state included); it still refreshes the caret, so a field that scrolls after synchronizing
  keeps its system caret in place. An unfocused editor keeps no text-input copy. The private copy counters attribute
  copies to the editor's own document (`rich.documentFlattens`) apart from other documents such as code-fence line
  numbers (`rich.otherDocumentFlattens`). New additive APIs: `SourceSnapshot::UnitAt` and
  `SourceSnapshot::LineStart`, and the protected virtual `RichTextEditor::KeepsDefaultTextInputState`: a derived editor
  that overrides `ExportTextInputState` or `ImportTextInputState` is always called through them; one that keeps both can
  opt in to the snapshot path.
  - Validation: the counted gate and its behaviour tests (`DxUi.EmbeddedTests.exe --test-rich-text-input-copies`, also in
    the Embedded suite: a seeded differential of every windowed read against the flattening code over CJK, emoji and ZWJ
    sequences, combining marks, CRLF, tabs, right-to-left text and long runs; the keystroke notification; filtering and
    opting-in subclasses on the TSF and embedded paths) and the IME copy gate, now gating `RichTextEditor`, in x64 Debug,
    Release and ASan Debug, with receipts under `Measurements/PerformanceAndMotion_2026-11-13/W7.4`. A real IME
    composition and the focus-taking NativeTextInput suite remain for the developer.
- A pointer move walks the control tree once (`W2.9`). A window host keeps the hit result of `WM_SETCURSOR` for the
  mouse message Windows delivers with it, and an `EmbeddedHost::DispatchPointer` shares one result between its hover
  update and its dispatch; no result outlives its pointer event. The result is keyed by the exact point, the root, the
  interaction revision and a new hit revision, which moves on popup open, close and refilter, scroll offsets, page
  transitions, `Splitter`, `Slider` and `PageIndicator` hit geometry, overlay dismissal, size, DPI, device loss, detach and
  hiding. New public `Control::InvalidateHitTest()` moves it; a control class outside the library (a subclass of a
  library control included) turns reuse off while attached unless its constructor calls the new protected
  `Control::DeclareHitTestReported()`. Measured on the same fixtures before and after: `FX14` went from 2 to 1 tree hit
  tests per move on the embedded host and from 2 to 1 per announced move on the window host (`FX14` window steps now make
  the cursor query `WM_SETCURSOR` makes), and `FX2` popup hover from 2 to 1. `Label` and `Button` visual preparation no
  longer run an `IsControlInTree` search, and plain labels (no mnemonic, no typography override) are no longer prepared:
  a live-resize step of `FX10` went from 11 membership searches and 10 plain-label preparations to 0. A seeded
  differential against the uncached hit test on both hosts, lifetime tests (removal between the cursor query and its
  move and from inside the control's own callbacks) and the `Label` gallery tiles at 100%, 150% and 200% are unchanged.
  New work counters: `frame.hitTests`, `frame.hitTestReuses`, `frame.preparationMembershipSearches` and
  `frame.plainLabelPreparations`. Native menu popups are covered only by the focus-taking suites, which were not run. After review: the open `ComboBox` popup's layout inputs (`ResetPopupLayout`, and any recomputed placement that differs from the previous one) and any theme change also move the hit
  revision; the window host takes the cursor query's point from the `WM_NCHITTEST` of the same delivery and opens the
  event only for a client-area `WM_SETCURSOR` of its own window; a declaration covers exactly the declaring class
  (`typeid`), so a subclass declares for itself; a control destroyed while attached leaves the unreported count; a host
  says why it reuses nothing (`DebugGetUnreportedHitControlCount`, `DebugGetFirstUnreportedHitControlType` and a
  `HitReuseOff` trace event); a class derived from `Label` keeps visual preparation (an overridden
  `PrepareVisualContent` is still called) and a label whose mnemonic or override is cleared stops being prepared. Each
  place that moves the revision is named and a test suppresses each one alone to show a press then reaches a stale
  control. The window host's one hit test per move is seam-driven until the interactive real-input test
  (`TestPointerHitRealInputReusesTheCursorQuery`, Menu suite) runs.
- Built performance fixtures FX9 (large-list scroll), FX10 (live resize) and FX12 (dense screen) on the fixture framework
  (performance and motion plan W0.4), with WARP baseline receipts under `Measurements/PerformanceAndMotion_2026-11-13`.
  FX9 scrolls a Grid over a synthetic 100,000-row or 1,000,000-row model and a 10,000-row Tree for 10 s of the fixture
  clock at 120 Hz; FX10 sweeps a FlexPanel, FormPanel, Grid and RichTextEditor screen from 800x600 to 3840x2160 in 30
  steps; FX12 records full frames, one hover change, one label change and scrolling on 2,000 controls (also at 3840x2160
  and 192 DPI), a 10,000-control form and 120 distinct text-format keys. A fixture variant can now be declared
  receipt-only: receipts and timing run it, the ordinary suites' determinism gate leaves it out. A new private work
  counter, `text.formatCacheTrims`, counts each clear of the host's text-format cache above its key bound.
- Performance fixtures FX8 rich typing and FX11 motion (performance and motion plan W0.4) are built on the fixture
  framework, with WARP x64 Release receipts under `Measurements/PerformanceAndMotion_2026-11-13/FX8` and `FX11` as the
  "before" baseline.
  - FX8 edits a `RichTextEditor` document with math, diagrams, raster and SVG images, a table and a numbered code fence
    (100 inserts in prose, in the fence and next to the table, 10 Enter presses, 50 arrow keys, a 30-step resize); its
    `full` variant is the plan's 64 Ki-unit document and runs only for receipts. Variants `source` and `multiplier` (and their
    `-full` forms) lay the same document out through the v0 document layout: Source mode in chunks, and Rich mode without
    Markdown rendering at line height 1.5 as one whole layout.
  - FX11 records ticks, frames, layouts and allocations of a `PageHost` slide, a `Tree` expand and collapse, `Toggle`,
    `Checkbox` and `Slider` changes and a `ComboBox` popup at 30/60/144/240 Hz on the frozen clock, on both hosts.
  - The fixture model gains `Definition::settlePreparation` (the embedded runner repeats a step's frame until
    cooperative preparation finishes); the full-size FX8 variants are `receiptOnly`.
  - New private work counters in the rich-document group: `chunksLaid`, `diagramPreparations`,
    `displayUnitsWritten`, `elementsBuilt`, `imageUploadBytes`, `mathPreparations`, `preparationTurns`,
    `svgRasterizations` and `wholeLayoutsLaid`.
  - Library fix: `ControlHost::DebugAnimationTickForTest` now ends the dispatcher subscription of a tick that settles the
    host, as a dispatcher tick does; it used to clear only the host's id, leaving a dispatcher entry with a dangling host
    that the process failed on at exit. The production dispatcher path was not affected.
- Build performance fixtures `FX6` (accessibility), `FX7` (IME) and `FX13` (whole application) on the fixture framework
  (performance and motion plan W0.4), each on the embedded host with WARP receipts under
  `Measurements/PerformanceAndMotion_2026-11-13/`. `FX6` runs the W8.1 mutations with no UI Automation client and with
  one (the client gate's test switch, so counts never depend on event arrival), 100 `Slider` steps, a 200 px `Splitter`
  drag and a 64-step word walk over a 64 Ki-unit document through the text range provider. `FX7` composes and commits
  ten syllables through the production TSF store in a 64 Ki-unit `TextField` and `RichTextEditor`, one lock
  per step. `FX13` idles a 34-control application for 60 simulated seconds with nothing armed and with a focused caret,
  replays one second at the native 10 ms timer period, then hides it; `DxUi.ControlTests.exe --fx13-cold-start` measures
  cold start to the first presented frame of fresh processes as a receipt-only real-time record outside the
  determinism gate. A new work counter, `accessibility.wordUnitsVisited`, counts the units text-range word movement steps
  over; a definition's `largeAllocationBytes` adds the per-step `cppLargeAllocations` counter. The W8.5 TSF doubles
  are available to fixtures in `Embedded.Tests.TsfDoubles.h`. Library behaviour is unchanged; hardware video memory,
  timing and the interactive screen-reader and real-IME parts of the W8 gates remain open.
- Build performance fixtures FX1 (idle carets), FX2 (ComboBox popup and typing), FX3 (Grid scrolling, resizing, keys,
  grouping and select-all) and FX14 (tooltip path) on the fixture framework (performance and motion plan W0.4), with
  their WARP x64 Release baseline receipts under `Measurements/PerformanceAndMotion_2026-11-13/`. FX1 and FX14 run on the
  embedded and window hosts; FX2 (whose popup is a native window on a WindowHost) and FX3 (too slow on a window for the
  suites) on the embedded host. Time is the frozen fixture clock: FX1 simulates 10 s per field at one tick per 100 ms,
  which the receipts say. FX4 (menus) stays declared: a MenuPopup session needs the interactive desktop. Variants gain `receiptOnly` for full-size scenes
  the suites skip (FX3's 200,000-row, 10,000-group grouping); the tooltip hover path and `LargeGridModel` moved into
  shared headers so the fixtures reuse them. No library code changed.
- Add the performance fixture framework (performance and motion plan W0.4, part 1). Each fixture `FX1`-`FX14` has its
  own header with one `Definition` (hosts, size and DPI variants, phases of deterministic steps, budgets, timed phase,
  sources) and one `Scenario`; a catalog lists all fourteen, `FX5` (ComplexUi) built and the others declared from the
  plan. One definition serves every consumer: an embedded runner (every work counter per step and phase, the C++
  allocation sink and the W0.3 memory fields) and a WindowHost runner, the hardware timing harness
  (`performance-timing.ps1 -Fixture FX<N>[@variant]`), a determinism gate that runs every built fixture twice on WARP
  per host and names the phase, step and counter of any difference, step indexing for the incremental-versus-fresh
  oracle, and gate tests. The W0.2 timing fixture and the W0.3 memory receipt now run the FX5 definition (`--memory-receipt`
  writes the framework receipt), and an Embedded test requires the framework's FX5 counts to equal the W0.1 receipt's.
  `performance-fixtures.ps1` writes a fixture's receipt under `Measurements/PerformanceAndMotion_2026-11-13/<FX>/`
  with recorded provenance and a generated README; timing stays
  "not measured" outside a hardware calibration. FX5 counts are unchanged: a dirty frame paints 83 controls and makes
  54 C++ allocations in Release; a clean frame allocates and creates nothing. The other thirteen fixtures, their
  receipts and every hardware timing field remain open.
- End each embedded performance-fixture frame with a flush of the immediate context, as an application's present does
  (performance and motion plan W0.4). Without it WARP kept every frame's queued work and released surfaces in process
  heap memory, so receipts showed private bytes growing about 80-90 KB per composited frame without bound (FX6, FX13)
  and up to about 950 MB in the FX10 resize sweep; with the flush they plateau, and a hardware adapter and the native
  `WindowHost` (which presents every frame and flushes on resize) stay flat either way. The embedded contract and the
  hosting guide now say that the application submits its immediate context every frame. Every embedded fixture receipt
  is taken again; their work counters are unchanged. The IME copies scenario and the FX7 fixture now share one set of
  TSF doubles (`Embedded.Tests.TsfDoubles.h`).
- `Control::Measure` now caches each control's results, shared by every parent (performance and motion plan item W6.2):
  two slots (four for a control whose size depends on the maximum) keyed by exact constraints within one context (measure revision, host, typography revision, DPI, flow and
  density), out of line so a never-measured control pays one pointer. `FlexPanel`'s per-child measurement records and
  `FormField::_measureCache` are gone. A new protected `Control::MeasureDependsOnMaximum` (default `true`) lets a
  non-wrapping control reuse one size across maxima; `Label`, `Button`, `Checkbox` and `TextField` while they do not wrap,
  `Toggle`, `RadioButton` and `ComboBox` declare it. The public contract now states that a control must call
  `InvalidateMeasure` whenever anything its `MeasureOverride` reads changes; a Debug-only verification mode re-runs the
  measurement on every hit in the layout tests. Measure invalidation was added where a measured input changed silently
  (a button's first disclosure state with a content font size; a masked multiline field's reveal state, mask policy and
  focus-time mask epoch). New `layout` work counters count hits, misses, evictions, executions and verification
  mismatches. On `FX10` and `FX12` form-layout no MeasureOverride runs for an unchanged key. Every control is 8 bytes
  larger (the size probes were raised with the reason).
  An intrinsic arrangement no longer aborts when a child changes its own geometry while it is arranged: a `Grid`'s
  scroll clamp had left every later sibling (`FX10`'s rich editor) unarranged until another change. `FX12` gains
  library-laid-out form variants (`form-layout`, `form-layout-10k`) with label-size and column-width phases, and a
  `layout.arrangedChildren` counter; the native incremental oracle replays `FX10` and `FX12`.
- Stop copying the whole document on every TSF call. A `TextField` and an editable `ComboBox` now keep their text in
  one immutable shared buffer that the native host's text-input cache, the TSF store and undo history share; reads,
  selection changes, extents, synchronization and caret moves no longer copy it, and only an edit makes a new buffer.
  At about 64 Ki units a TSF lock in a `TextField` went from up to 33 document-sized allocations (about 5.6 MiB per
  composed syllable) to at most one. Commit keeps its double import and single undo step; masked fields keep TSF
  deactivated; the prefix/suffix `TS_TEXTCHANGE` notifications are unchanged. The last holder of a buffer zeroes its
  whole allocation before freeing it, and a growing edit copies first, so no block of shared text leaves unwiped. A
  derived `TextField` or `ComboBox` that overrides `ExportTextInputState` or `ImportTextInputState` is always called
  through them, under TSF as under IMM; one that keeps both can opt in to sharing through the new protected virtual
  `KeepsDefaultTextInputState`. A text control reads empty text, never a missing buffer, while it is destroyed. An
  editable `ComboBox` now filters its popup and matches its selection by committed text: a composition preview no
  longer rebuilds the open popup, and the commit filters by the result; a preview left by focus loss or a store
  teardown becomes the committed text, and the popup and selection follow it. `RichTextEditor` still flattens its
  document per TSF import (its snapshot export is separate work).
  - Validation: the counted IME copy gate with the override, opt-in and preview-settling cases
    (`DxUi.EmbeddedTests.exe --test-ime-copies`, also in the Embedded suite) and the TextField-suite release-wipe,
    shared-holder and teardown-read tests in x64 Debug, Release and ASan Debug, with receipts under
    `Measurements/PerformanceAndMotion_2026-11-13/W8.5`. A real IME composition under `test.ps1 -Interactive` and the
    focus-taking NativeTextInput suite remain for the developer.
- Rich image decoding no longer copies its encoded input (performance and motion plan W7.8): `RichImage::Decode`
  streams the caller's bytes in place for the duration of the call and `LoadFile` decodes from its single read
  buffer, so a 16 MiB file peaks at one encoded buffer instead of two. A GIF first frame is copied into its canvas at
  its offset and composed in place, and EXIF orientation is applied in place for square images and the
  non-transposing orientations; only a transposing orientation of a non-square image keeps one extra decoded-size
  buffer. Results, caps, cancellation points and decoded pixels are unchanged. The new Embedded
  `TestRichImageDecodeMemory` (`--test-rich-image-decode-memory`) checks the bound on a PNG, oriented JPEGs, a
  two-frame GIF on and off its canvas, and a PNG at the 16 MiB encoded cap; before and after numbers are in
  `Measurements/PerformanceAndMotion_2026-11-13/W7.8`.
- Hover and hit index (performance and motion plan W7.9): a rich-text hover no longer scans every semantic element.
  Semantic geometry indexes its titled link, image and abbreviation spans and its hover-underlined link, footnote
  reference and backlink spans by display range when a preparation publishes, and a hover title or underline lookup is
  one binary search; nested, overlapping, adjacent, empty, wrapped and right-to-left spans resolve exactly as the full
  scan did (seeded differential test). The host remembers the last resolved title with its point, modifiers and the
  editor's hover key (geometry generation, viewport, scroll, enabled, visible, editable) and resolves again only when
  one changes, so an animation tick with an unchanged pointer resolves nothing; edits, scrolling, zoom, width, density
  and re-preparation each make it resolve again (tested on both hosts). On a 601-element document, element scans per
  pointer move over a link fall from about 1,205 to 0 and title resolutions per unchanged-pointer tick from 2 to 0;
  plain-text moves already invalidated nothing. New `rich.hoveredTitleCalls` and `rich.hoverScanElements` work counters;
  the remembered title is a registered retained cache.
- Grid data paths (performance and motion plan W2.5): a Grid reads its model's groups and column descriptions once per
  data revision (`NotifyDataChanged`, `SetModel`, `SetDelegate`, a group toggle it asked for, `ApplyColumnLayout`, or a
  changed row, group or column count) and paints, hit-tests and moves the keys from those copies, so a steady frame no
  longer collects the groups about ten times nor asks `GetColumn` once per header and cell. Row tops are a binary search
  of a collapsed-row prefix instead of a walk over the groups (O(G^2) per grouped frame before); arrow keys, Page keys,
  Home, End and clicks list no rows; Shift and Ctrl+Shift ranges list only the rows they select. `GridSelectionModel`
  gains `GetEpoch`, which moves exactly when the ordered selection changes and replaces the copy a gesture took to
  compare it (1.6 MB after a 200,000-row select-all); `AssignInOrder` and `SetSelectedRowIds` answer membership through
  an ascending copy behind a table of bits instead of a hash set. A change to groups or columns that is not published
  with `NotifyDataChanged` now shows only at the next notification, as the contract always required (see "Grid data
  caches" in the controls contract); diagnostics builds verify it with `Grid::DebugSetDataPathVerification`, which the
  Grid suite runs fatal. On `FX3` (Release, WARP, each step with its frame) a steady grouped wheel step drops from 36,142
  C++ allocations to 93 and an arrow after the select-all from 30,155 to 89, with every frame's pixels unchanged; the gate is in
  `Embedded.Tests.PerformanceGridDataPaths.h` and the equality tests in `Controls.Tests.GridDataPaths.cpp`. A dirty
  ComplexUi (`FX5`) frame drops from 54 C++ allocations to 2 in Release, and from 257 to 23 in Debug and ASan Debug (the
  scene's Grid formatted a "Column N" title for each header and visible cell); the work-counter, FX5 and trace-provider
  gates pin the new Release count from one constant, with
  the receipt under `Measurements/PerformanceAndMotion_2026-11-13/W2.5/WorkCounters`.
  `performance-fixtures.ps1 -OutputRoot` now writes the generated README's links from the directory it writes them in (they
  were one level too shallow under a nested output root).
- Make the `FX6` accessibility performance fixture deterministic (performance and motion plan W0.4). With a client
  listening, an embedded view queues each UI Automation property change for a thread-pool work item; whether a change
  coalesced with one still queued, and whether the queue had to grow, depended on how far that work item had got, so one
  step made 118 or 120 C++ allocations and the determinism gate failed about one run in two. A test-only switch,
  `DebugSetAccessibilityNotificationDeliveryManualForTest`, keeps the owner's queuing unchanged but submits no work item,
  and `DebugCompletePendingAccessibilityNotificationsForTest` empties the queue as one delivery would, without raising
  anything; `FX6` completes the queue before each publication, so nothing it does reaches UI Automation whoever listens
  on the desktop. Library behaviour outside tests is unchanged.
- Built performance fixture `FX4` (menus, plan W0.4) as the first interactive-only fixture: a 4,096-row `MenuPopup`
  opened, stepped 100 times with the keyboard and closed, an open/close cycle and ten menu sessions in an embedded-only
  application, with its own runner in `DxUi.ControlTests.exe`. `Definition::interactiveOnly` marks a fixture that takes
  the foreground: both determinism gates, both receipt commands, `performance-fixtures.ps1` without `-Interactive` and
  the timing harness skip it with `FX4: interactive, not run`, and the catalog JSON exposes the flag. Its determinism
  gate is `TestPerformanceFixtureFx4IsDeterministic` in the interactive `Menu` suite and its receipt is
  `performance-fixtures.ps1 -Fixture FX4 -Interactive`, a child of the interactive desktop lease that refuses without
  it; a blocked activation or input reaching the menu fails the run without a receipt. New work counters
  `frame.shadowPasses`, `frame.d2dDevices`, `frame.compositionDevices`, `frame.swapChains`,
  `popups.backdropBlurPasses`, `popups.menuPopupPaints` and `popups.menuRowsPainted`; no behaviour changes. FX4 has
  not run yet: its run sheet is in `Measurements/PerformanceAndMotion_2026-11-13/FX4/README.md`.
- One frame schedule per host (performance and motion plan W3.1). Each `ControlHost` keeps per-control requests and
  ticks only the controls holding a due request, never the tree. Additive API: `ControlHost::RequestAnimation(control)`
  (every frame while `Tick` returns true), `RequestAnimationAt(control, dueTickMs)` (one tick at a deadline) and
  `CancelAnimation(control)`. `RequestAnimation()` without a control keeps working: it ticks the visible tree once and each
  control whose `Tick` returns true keeps a request of its own; derived controls should name themselves instead. Every
  library control now requests for itself, and the carets of `TextField`, editable `ComboBox` and `RichTextEditor` sleep
  between blinks on one deadline per phase flip at their existing periods. Native hosts share one dispatcher timer per
  thread: the existing periodic cadence only while some control needs every frame, otherwise one coalescable one-shot
  timer for the earliest deadline, and nothing when nothing waits (a focused field: about 19 wakes in 10 s instead of
  about 1,000). The first tick after idle no longer adds a phantom 8 ms frame. Hidden, minimized and
  presentation-hidden hosts hold their schedule and are not woken; a deadline that passed meanwhile fires once on show.
  `Panel::Tick` and `PageHost::Tick` called during a host's scheduled wake no longer walk their children (a direct call
  still does). Embedded: `NeedsAnimation()` stays true while a deadline is pending and `AdvanceAnimation` ticks only due
  requests; the clock rules are unchanged. A dispatcher window that survives until thread-local destruction (a host left
  attached when its thread ends) is torn down without entering DxUi work, so the thread's exit no longer fails for a
  missing failure host. New private work counters: `wakes.deadlineTimer`, `frame.tickCalls`, `frame.tickRequesters`,
  `frame.tickLegacyTreeWalks`, `frame.tickDiscoveryWalks` and `frame.tickHeldWhileHidden`.
- Added counting COM wrappers for test executables (performance and motion plan W0.1): around the Direct2D factory,
  device and device contexts (up to `ID2D1DeviceContext7`) and the DirectWrite factory, installed through a private
  thread-local factory seam that the embedded and native hosts use and that returns the system factories unchanged when
  no test installs it. They count every creation that reaches Direct2D and DirectWrite by resource kind, and every
  Direct2D draw call in the new `frame.drawCalls` work counter, which is populated only where they are installed. On the
  ComplexUi fixture they see exactly the creations the counted helpers count, kind by kind, on every dirty and clean
  frame, change no pixel, and report a deliberately uncounted brush as a mismatch.
- Added private work counters (performance and motion plan W0.1): a thread-local record of plain increments, present in
  every configuration, counting `Paint` executions, paint/tick/hit-test walk visits, preparations, compositions, native
  renders and presents, repainted pixels, wakes by source, UI Automation snapshot builds with records and bytes, GDI
  backdrop captures and every counted native resource the library creates. Library code now creates text layouts and
  formats, geometries, stroke styles, brushes, gradient stops, bitmaps, effects, command lists, layers, device contexts and
  D3D11 devices, and draws `DrawText`, only through counted helpers; `Tools/tests/Test-CountedCreation.ps1` fails on a raw
  call whatever its receiver. Tests measure deltas with `WorkCounterScope` and count destructions and churn with a
  `ResourceLifetimeTracker`. The ComplexUi receipt records a dirty frame painting all 83 controls with 54 C++ allocations
  (Release) and a clean frame with none, no creation and no churn. Counting COM wrappers in test executables and a
  Direct2D draw-call count remain open.
- An unattached `ControlHost` that only measures text (`GetWriteFactory`, `GetTextFormat`) now borrows the
  process-shared DirectWrite factory instead of creating the owner thread's D3D/D2D graphics pool. That pool was
  never released (only the last attachment's detach releases it), so it leaked for the thread's life and its default
  adapter policy refused every later `Attach(hwnd, {.forceWarp = true})` on the thread with `ERROR_INVALID_STATE`.
  - Validation: `TestUnattachedHostTextMeasurementLeavesAdapterPolicyFree` in the WindowHost suite (unattached
    measurement before and after forced-WARP and default attachments); full Control and Tooltip suites in suite order.
- UI Automation conformance (performance and motion plan W1.3): a window host answers `WM_GETOBJECT` with a
  zero-extended `UiaRootObjectId`; a `Button` with a toggle state exposes Toggle and no longer Invoke; composition
  changes raise `TextEditChangeType_Composition` with the changed part of the composition string and a commit raises
  one `TextEditChangeType_CompositionFinalized` with the committed text instead of an empty `Composition`; `Detach`
  after the window was destroyed without `WM_NCDESTROY` reaching the host releases the accessibility target and
  disconnects its root provider; the empty snapshot published on detach or root swap is made once at registration,
  so retirement allocates nothing. Behaviour change: an unnamed `TextField` or `ComboBox` now has an empty UIA
  `Name` (its content stays in `Value` and `Text`); give it a label or an accessible name. Covered by new cases in
  the Accessibility and Embedded suites; physical screen-reader and IME acceptance remain separate.
- Make the TSF text store follow the documented query semantics. `GetACPFromPoint` honors `GXFPF_ROUND_NEAREST`
  and `GXFPF_NEAREST` and reports `TS_E_INVALIDPOINT` for a point outside every character box instead of an invalid
  position. `GUID_PROP_INPUTSCOPE` is served through the attribute requests, and the new additive
  `TextField::SetInputScope` (`Default`, `Number`, `Url`) reaches TSF; NumericStepper fields report `Number`. External
  edits notify `TS_TEXTCHANGE` without the common prefix and suffix, never splitting a surrogate or CRLF pair. The
  native store reads `GUID_PROP_ATTRIBUTE` after each edit session and publishes the conversion target and clause
  boundaries through a pure, tested mapping instead of clearing them on every range update.
  - Validation: new non-activating TextField-suite cases in `Controls.Tests.TextStoreComposition.h`. The real Japanese
    IME check under `test.ps1 -Interactive` and the focus-taking NativeTextInput suite remain for the developer.
- Pointer moves no longer repaint for a tooltip that has nothing new to show (`W1.6`). While a delayed tooltip waits
  for its show delay, `TooltipLayer::SetTooltipDelayed` stores a moved origin for the same text and reports no change,
  so the native and embedded hosts neither invalidate nor wake; the tooltip still appears at the last pointer origin.
  A `Tree` row's tooltip is now anchored where the pointer entered the row instead of following the pointer, and
  `Tree::OnMouseMove` no longer invalidates a second time after `ControlHost::SetTooltip` already did. Measured on the
  same fixtures before and after: 50 moves inside one control during the hover delay went from 50 to 0 native and from
  50 to 0 embedded invalidations; 50 moves within one `Tree` row went from 100 to 0, and crossing to the next row
  causes 1. `TestTreeTooltipTracksPointerWithinSameRow` encoded the old tracking and is now
  `TestTreeTooltipStaysAtRowEntryOriginWithinSameRow`. A shown delayed tooltip still follows the pointer, and `Grid`
  cell tooltips keep tracking the pointer; the gallery has no `Tree` tooltip tile, so no capture changed.
- Fix five text-correctness defects. An additive `Caret(position, CaretAffinity)` overload on `PreparedLayout` and
  `PreparedDocumentLayout` places a caret at a soft wrap at the end of the upper line (`Upstream`) or the start of the
  next (`Downstream`, the existing `Caret(position)`); the editor's ordinary layout carries that visual affinity, so
  `End` on a wrapped line shows the caret at the upper line's end, without the affinity entering source, text-service or
  UIA ACPs or undo. `TokenizeBuiltinCode` keeps the first 4,096 tokens of a longer block coloured instead of dropping
  all colouring. Double-click word selection decodes surrogate pairs before classing, so supplementary letters such as
  U+20000 U+20001 select as one word. `StatusStrip` leading elision chooses a grapheme-safe cut from one layout's
  cluster metrics instead of a binary search of layouts that could start inside a cluster. Multiline `TextField`
  paints its text and selection at the unsnapped text width its caret and hit-testing use, so they wrap identically at
  125% and 150%.
  - Validation: new cases in `Controls.Tests.RichTextLayout.cpp`, `Controls.Tests.RichTextEditor.cpp`,
    `Controls.Tests.TextElements.cpp`, `DxUi.Tests.Controls.cpp` and `DxUi.Tests.MultilineText.cpp`. Gallery captures
    of the `StatusStrip` and multiline `TextField` tiles at 125% and 150% remain open: the gallery harness renders one
    scale only.
- Presented-frame truth test (performance and motion plan item `W0.6`). New WindowHost suite cases
  `TestWindowHostPresentedFrameAfterPartialPresentsIsCurrentOnWarp` and `...OnHardware` present a full frame, a partial
  frame over rectangle A and one over an overlapping rectangle B, and read the image the compositor shows through a new,
  reusable, non-activating test-harness capture (`Tests/Support/Support.Tests.PresentedWindowCapture.h`: `DwmFlush`,
  then `PrintWindow` with `PW_RENDERFULLCONTENT` of a per-monitor-aware window placed off-screen at the bottom of the
  z-order, answering PrintWindow's own `WM_PAINT` so the host neither renders nor presents during the read, and waiting
  for a frame-identifying pixel one compositor frame at a time). On WARP and on an NVIDIA GeForce RTX 5080, in both
  `HwndSwapChain` and `CompositionSwapChain`, the presented image after B has 0 BGRA differences from a full render of
  the same state, outside B included; the back buffer read before B's `Present` holds frame 0's A-only pixels; a
  negative control whose dirty rectangle misses a change shows exactly the missed pixels. A machine without a hardware
  adapter reports the hardware case as a capability skip (allowed on GitHub-hosted Windows runners). New diagnostic
  overload `ControlHost::DebugRenderDirtyRectForTest(rect, prePresentBackBuffer)` reads the back buffer before
  `Present`. The observation is recorded in `Specs/Rendering/Rendering_Win32Host.md` with captures under
  `Measurements/PerformanceAndMotion_2026-11-13/W0.6/`. ARM64 execution remains a separate gate.
- Plan evidence anchors are now checked (`W0.11`): `Tools/tests/Test-PlanAnchors.ps1`, run by
  `Tools/tests/Invoke-ToolingTests.ps1` and so by `validate.ps1` and `test.ps1`, resolves every source anchor in
  `Specs/Plans/WIP/*.md` (`path:line`, ranges, comma lists, a file link followed by `:lines`, and `:lines`
  continuations) against the checked-out tree: the file exists, every line lies within it, and a symbol written
  directly before an anchor occurs in its file, or the anchor is reported as drifted with file, line and symbol.
  Anchors in ticked items are skipped. The rule is stated in `Specs/Testing/Testing_Validation.md` and pointed to from
  the spec-workflow skill; seeded fixtures fail for a missing file, an out-of-range line, a drifted symbol and an
  unresolved continuation. The performance and motion plan's 556 anchors now resolve: 49 anchors on 43 lines were
  repaired to name the file they meant (bare `DxUi.h` is `include/DxUi/DxUi.h`; `AnimationDispatcher.h`, `FrameRuntime.cpp` and `tokens.json` gain
  their directories; continuations that followed the
  wrong file now name `DxUi.Controls.cpp`, `DxUi.ComboBox.cpp`, `DxUi.RichSemanticGeometry.cpp`,
  `DxUi.RichImage.cpp`, `DxUi.Accessibility.cpp` or `DxUi.WindowHost.cpp`); no plan wording changed. Tooling only.
- Add memory metrics (performance and motion plan W0.3). `EmbeddedStatistics` gains `retainedTextLayouts`,
  `retainedTextLayoutUnits`, `retainedBitmaps` and `retainedBitmapBytes`, counted by `GetStatistics` through a
  read-only, allocation-free walk (never in Composite), with the `DXUI_HAS_RETAINED_RESOURCE_STATISTICS` header
  capability. A separate FX5 memory receipt (`dxui-complex-ui-memory-v1`), written by every Embedded run and on demand by
  `--memory-receipt` or `--memory-receipt-hardware`, records live tracked C++ bytes after scene build, warm-up and
  scrolling, retained resources per phase, `QueryVideoMemoryInfo` local and non-local usage on hardware (not applicable
  on WARP), hidden residency deltas and control object sizes; the timed benchmark and its paired inputs are unchanged.
  Compile-time probes hold `Control`, `Label`, `Button`, `Toggle`, `Checkbox` and `RadioButton` at their measured
  sizes. An Embedded suite test proves that a second FX5 lifetime returns every tracked byte and, in Debug on a D3D11
  debug-layer device, every DxUi-created device object. RichTextEditor text layouts are not yet counted; per-object
  DirectWrite and Direct2D bytes are not observable.
- Add the incremental-versus-fresh oracle (W0.5). Two identical scenes run one seeded mutation script; after every
  step the fresh scene drops every retained cache through the new diagnostic `ControlHost::DebugDropRetainedStateForTest`
  and `EmbeddedHost::DebugDropRetainedStateForTest`, every registered cache must report 0 entries, and the frames must
  agree exactly in premultiplied BGRA on WARP, in every control's bounds and state and in the UI Automation tree.
  Scripts cover text, bounds, visibility, hover, focus, press, captured drags, typing, wheel scrolling, theme, DPI
  96/144/192, right-to-left flow, density, the `ComboBox` popup, the frozen animation clock, detaching a hovered control
  and rich-document edits; a failure prints the script, seed, step, pixel and control and how to replay the seed alone.
  Retained caches are rows of the private registry `src/Controls/DxUi.RetainedCaches.cpp` (entries count and drop from
  one row, or an exemption with its reason), and `Tools/tests/Test-RetainedCacheRegistry.ps1` refuses an unlisted
  cache-named member. `EmbeddedHost::DebugReadSurfaceForTest` reads the view's surface exactly. A private test seam
  injects a stale `Label` layout as the negative control.
  - Validation: Rendering-suite tests `TestNativeRetainedCachesDropToZero`, `TestNativeIncrementalParityDetectsAStaleCache`,
    `TestNativeIncrementalParityLayout`, `TestNativeIncrementalParityInteraction`, `TestNativeIncrementalParityRich` and
    the embedded equivalents. Native partial frames remain unqualified until the presented-frame reader of W0.6 exists:
    the native oracle reads full-frame back buffers.
- Host recovery and input (performance and motion plan item `W1.1`). A native `WindowHost` whose device, swap chain,
  back buffer, target bitmap or `ResizeBuffers` fails to recreate while its window can present, or that loses the
  device, now arms one one-shot retry on its own HWND instead of staying blank or repainting in a tight loss loop: the
  first retry waits one frame (16 ms), each further failure doubles the wait up to 1 s, and a successful `Present`
  disarms it and resets the schedule (`Specs/Rendering/Rendering_Win32Host.md`). `EmbeddedHost` keeps no timer: a
  failed surface returns its HRESULT, stays dirty and requests no preparation of its own. Both hosts deliver the middle
  button's release to the new `Control::OnMouseMiddleUp` (the default declines). Embedded capture follows a button
  mask: a middle press the captured control accepts joins a primary drag, which then ends with the last button up.
  `ScrollPanel` at a scroll bound invalidates nothing and leaves the wheel unhandled, so an enclosing ScrollPanel
  scrolls. Resizing a native swap chain keeps the host's solid-brush cache (only a device change clears it), the dead
  non-diagnostic `Render` body is deleted, and the partial-present comment now names the real reason a `Present1`
  frame stays correct. New test hooks: `DebugSetRecoveryRetryClockForTest`, `DebugAdvanceRecoveryRetryClockForTest`,
  `DebugGetArmedRecoveryRetryDelayMs` and `DebugGetSolidBrushCreateCount`; the size-resource fault injection also fails
  an embedded surface's target bitmap at stage 3. A ScrollPanel forwards the middle release to its child in content
  coordinates (the child under the pointer, or the one owning its forwarded gesture) and no longer turns a middle press
  the child did not capture into a held capture. Validated with new WindowHost and Embedded suite cases on x64; ARM64 execution remains a separate gate.
- Grapheme next-step and caret snapping no longer segment from the start of the text (`W8.6`).
  `StepToNextTextElement` off the ASCII path and `SnapCaretIndexToTextElementBoundary` now search backward from the
  caret to the nearest pair that UAX #29 always breaks (GB4/GB5, or GB999 with GB3, GB6-GB13 excluded by the pair),
  through the new shared `FindTextElementSearchAnchor`, then walk forward; `FindPreviousTextElementBoundary` uses the
  same, wider anchor rule, which also stops between Hangul syllables and Indic consonants. Boundaries are unchanged:
  the 766-vector Unicode 17 corpus passes unchanged and a new differential test compares next, previous and snapping
  with the from-zero segmentation on that corpus and 4,096 seeded mixes, including lone surrogates. On 65,536 units of
  CJK and emoji a right arrow in `TextField` went from about 53,000 code units visited to at most 24, and a UI
  Automation character expansion reads at most 63 (gate 64); receipt in
  `Measurements/PerformanceAndMotion_2026-11-13/W8.6`. Regional-indicator runs, pictographic ZWJ chains and Indic
  linker chains still read back to their start.
- `gallery.ps1` captures individual gallery tiles at chosen display scales as review evidence. `-Scale 100,125,150,200`
  (100 to 300% in steps of 25) renders the same sheets through the same harness capture, non-activating, after giving
  every host, menu popups included, the requested DPI through `WM_DPICHANGED`; `-Tiles` (a control, a caption or a tile
  file name), `-Theme` (light, dark, rainbow-light, rainbow-dark, high-contrast) and `-Warp` select what is written and
  where it renders. Tiles go to `.build/gallery/<Platform>/<Configuration>/tiles/<percent>/<theme>/<tile>.png` with
  `receipt.json` (provenance) and `tiles.tsv` (pixel size and SHA-256 of the decoded pixels per tile and scale).
  `-CompareBefore`/`-CompareAfter` compares two captures, or a capture with a retained receipt, per tile and scale,
  lists the differing tiles and exits 1 on any difference. Without these options the published 100% sheets are
  unchanged and `docs/gallery` stays at one scale. Tooling tests cover the arguments, refusals, pixel digest, receipt
  and parity, including a seeded one-pixel difference; two Rendering-suite tests prove a 100% tile is today's sheet
  pixel for pixel and that 125% and 150% tiles have their frames' scaled pixel sizes. The first receipt, every tile of
  the five themes at 100, 125, 150 and 200% on WARP, is in `Measurements/PerformanceAndMotion_2026-11-13/G1`, and the `StatusStrip` and multiline
  `TextField` tiles at 100, 125 and 150% that `W1.5`'s gate names are in `W1.5` there.
- Add a hardware frame timing method that can confirm or rule out a small timing change (`W0.2`, an input to the
  D-P1 timing policy). `performance-timing.ps1` runs interleaved A/B/B/A sessions of fresh
  `DxUi.EmbeddedTests.exe --timing-method` processes, each at least 1,000 frames and 2 s. The test-only harness
  `Tests/Embedded/Embedded.Tests.FrameTiming.h` records per frame the UI thread's preparation and composition cycles
  (`QueryThreadCycleTime`) separately, the submission time, and GPU time from D3D11 timestamps inside a disjoint query,
  read one frame late. `Tools/FrameTiming.psm1` judges six metrics against declared equivalence margins (3% CPU,
  5% GPU) with two one-sided exact sign-flip tests, reports the minimum detectable effect, and classifies each metric as
  judged or advisory from its same-binary noise floor in a calibration. The runner activates the existing High
  Performance power scheme and restores the original however the study ends, never creating a scheme or elevating;
  pins only the measuring UI thread; and refuses a session whose `Tools/Watch-BenchmarkHost.ps1` idle preflight finds
  the host busier than 10%. Fixtures are pluggable (`FrameTiming::MakeFixture`); `FX5` is the ComplexUi scene. The
  canonical five-round receipt, the paired judge and the benchmark inputs copied onto baseline trees are unchanged.
  - Every timed dirty frame is a declared fixture step: a timed phase that cannot continue past its last step is
    replayed from a rebuilt scene, untimed between cycles (`Definition::timedPhaseRepeats` marks FX5's as repeating).
    A judged dirty run requires every frame to prepare work, and a metric whose clock step exceeds a tenth of its
    margin is advisory. Committed receipts are the retained form (per-run summaries, raw report SHA-256 and size,
    judged statistics); `Tools/Convert-FrameTimingReceipt.ps1` converts a full receipt and refuses any changed value.
  - Calibration, 15 November 2026, RTX 5080, source `9574105be`: FX5 dirty judges median preparation cycles (noise
    floor 0.55%), median submission time (0.55%) and median GPU frame time (1.24%); composition cycles, p95 UI-thread
    cycles and p95 GPU time are advisory. The first FX3 calibration timed about 100,000 frames past the end of the
    Grid's list per run (0.00% floors) and is not retained. Recalibrated with the declared-step rule (source
    `19e970047`), FX3 dirty judges median preparation cycles (1.85%) and median submission time (1.69%); its
    composition cycles (a constant ten clock steps), GPU median (5.64%, above its 5% margin) and both p95 values
    are advisory.
  - Runs are admitted on what disturbs the measurement instead of a 10% whole-host limit, which refused most runs on a
    32-thread machine with idle cores. `-PinCore auto` pins the quietest physical core and records its siblings; every
    run records the measuring thread's per-frame running share (thread cycles over time-stamp-counter ticks), every
    processor's busy share, the sibling's and own processor's other load and other processes' load in logical
    processors; each session records other processes' busy share of the measured GPU (`GPU Engine` counters). The
    default `interference-interim-v1` rule rejects a disturbed run and repeats its session; `-Admission Legacy10` keeps
    the original rule. Existing data show that whole-host load did not predict differences while the measuring thread's
    own running share did. `-Purpose LoadSensitivity` (synthetic load through `DxUi.EmbeddedTests.exe --busy-load`)
    will set the final limits; its run is pending.
  - The measured process keeps its own helper threads off the measuring core through CPU sets (`-CoreIsolation On`,
    no elevation): FX12's Direct2D and driver threads had kept the measuring core's sibling 46 to 82% busy, and a busy
    sibling makes frames about 50% slower. Rule `interference-interim-v2` (default) allows 10% of other work on the
    measuring processor, adds a session steadiness clause (the four runs' other load within 2 logical processors) and
    leaves the study's own processes out of the preflight; a refused preflight waits and retries, every session is
    checkpointed and an interrupted study resumes. A partial load-sensitivity study (26 of 30 sessions, stopped by a
    desktop burst) found 2 extra busy logical processors within the FX5 margins (+1.6%), 4 outside (+3.2%) and a busy
    sibling at +46 to +52%. FX12 declares its timed phase repeatable.
  - Validation: `Tools/tests/Test-FrameTiming.ps1` (statistics, resolution rule, retained-form conversion; runner with
    shimmed executable, `powercfg`, build and observer, including restoration after a failed run and a refused
    preflight) and the WARP mechanics check `--test-frame-timing` in the ordinary `Embedded` suite, which now also
    checks that FX3 replays its 100 declared wheel notches with every frame preparing work.
- Four control defects are fixed (`W1.2`). `CardPanel::SetCornerRadius` repaints once when the radius changes and
  not at all for the same value. `Grid` keeps the unrounded offset the wheel's deltas lead to and draws the row nearest
  to it, so a precision touchpad's small deltas are no longer lost downward or rounded a whole row upward: four 30-unit
  deltas now scroll the three rows one notch does and four opposite ones return to the start row (before: 0 rows down,
  4 rows up); any other scroll restarts that target. `Grid`, `Tree` and a multiline `TextField` read lines per notch
  through one shared helper (`SPI_GETWHEELSCROLLLINES`, refreshed when a window host receives `WM_SETTINGCHANGE`,
  `WHEEL_PAGESCROLL` scrolling one page, 0 scrolling nothing) instead of `Grid` and `Tree` hard-coding three; tests
  replace the setting through the new diagnostics hook `DebugSetWheelScrollLinesForTest`, never the user's setting.
  `Ctrl+Shift+click` (and Ctrl+Shift with a movement key) in an extended `Grid` now adds the visible anchor-to-row range,
  skipping collapsed groups, to the existing selection and keeps the anchor, as Windows lists do; UI Automation names
  only the rows that joined. An embedded host, which receives no `WM_SETTINGCHANGE`, reads the setting again before each
  wheel event it dispatches, so its controls always use the current value, as `TextField` did before. New tests in the
  Control, Grid, Tree, Accessibility and Embedded suites cover each case.
- Use the pinned shared CI engine for DxUi changelog commands and validation. Reverts keep the original pending fragment and add a new one. The benchmark solution validator stays usable on historical revisions.
- Keep the lazy changelog compatibility module in the conservative benchmark path classifier so the tooling import-coverage check can follow its literal import.
- Moved the RedSalamander source-import records from the stray `Specs/Done/` folder to `Specs/SourceImport/`, where
  RedMonitor keeps its own (convergence CV-6-03, B-05). The records are unchanged; `Tools/Validation.psm1`, the scope
  planner's compiled-only exclusion, four tooling tests and every guide and spec that cites them follow. Validated with
  `validate-specs.ps1`, `validate-dependencies.ps1`, `validate-test-port.ps1`, `Test-Validation.ps1`,
  `Test-TestPort.ps1`, `Test-NativeScope.ps1`, `Test-ScopedTesting.ps1` and `Tools/Test-Changelog.ps1`.
- Moved the vcpkg tool pin in `vcpkg-tool.json` from `9e593bb1` to `aeb162b7`, the same commit as the baseline and
  as RedSalamander's pin (RedHome CV-4-07, register C-07). The managed checkout's scripts and triplets now come from
  that commit and its bootstrap downloads vcpkg-tool 2026-09-26 instead of 2026-07-27; package ABI hashes change, so
  the first restore rebuilds the dependencies. Consumers are unaffected until their DxUi pins move. Compiler-free
  checks pass; native qualification runs on `main` after merge.
- Moved the vcpkg `builtin-baseline` in `vcpkg.json` from `9eec002d` to `aeb162b7` (microsoft/vcpkg, 2026-10-22),
  RedSalamander's baseline, so every repository resolves ports from one baseline (RedHome CV-4-07, register C-06).
  Between the two baselines only `7zip` and `sqlite3` change, and this repository uses neither, so no dependency
  version changes. Compiler-free checks pass; native qualification runs on `main` after merge.
- Gave `Specs/Build/Build_UnifiedCI.md` the skeleton every RedSalamanders repository now shares (convergence
  CV-6-03, B-08): the same headings in the same order, one common text above `## Project adapter` built from the
  paragraphs the six files already shared, five stale statements corrected to the engine's `Specs/CI.md`, and every
  DxUi-specific sentence, the SDK producer facts included, moved unchanged into the fixed adapter subsections. Prose
  only; no CI behavior changed. Validated with `validate-specs.ps1` and `Tools/Test-Changelog.ps1`.
- Gave the specifications the same shape as every RedSalamanders repository (convergence CV-6-03): the common
  `Specs/README.md` structure and WIP and Done index headers, the four common plan statuses (the performance and
  motion plan moves from `SPEC READY` to `ACTIVE`, still not started), the common CODEOWNERS file, which owns the
  same paths, and the common `Measurements/` archive rule in `Testing_RunEvidence.md`. No behavior, build input or
  test changed. Validated with `validate-specs.ps1`, `Tools/tests/Test-CodeOwners.ps1` and
  `Tools/Test-Changelog.ps1`.
- Retired the repository-local `build-dxui` agent skill, now folded into the shared `native-build` skill in `RedHome`
  (convergence CV-2-12). Every rule and code line of it is in the shared skill, with DxUi's commands, the toolset
  pinned restore, the single-test filter and watchdog, and the interactive-suite rules in its
  `references/repository-facts.md`. Claude Code (the `redhome` plugin), Codex, and Copilot list the shared skills
  from this repository. `AGENTS.md` points at it. No build, test or product input changes.
- Agent guidance now matches the other RedSalamanders repositories (`RedHome` convergence step CV-6-02). There is
  one identical `.github/copilot-instructions.md` pointer to `AGENTS.md`, and the shared-skill pointer sits directly
  under `## Skills`. The drive-root, scoped-testing, Changes, native build and Unified CI sections use the text every
  repository shares. A new shared "Interactive desktop tests" section states the focus rule, while DxUi's own
  `test.ps1 -Interactive` and release facts move into "Workflow and validation". The introduction names all five
  consumers and their API revisions, and `consumer-integration` no longer says API revision 5 only. The common
  `.gitignore` block ignores `.claude/settings.local.json` and `.claude/scheduled_tasks.lock`, and `capabilities.json`
  gains `product` and `status`. The consumer interface is unchanged, and nothing compiles differently.
- The window-hosting contract now records why `ControlHost`'s per-thread graphics pool creates its device on the
  default adapter instead of the adapter of each window's monitor: every host on the thread shares that device, a
  window can cross adapters at any time, and a message-driven host presents only invalidated frames. This is the
  by-design outcome that RedHome register row H-17 (CV-6-08) allows for DxUi. Documentation only; behavior unchanged.
- Converged the remaining root files with every RedSalamanders repository (convergence CV-6-03, B-12 default):
  `CONTRIBUTING.md` is the common text with all of its DxUi rules kept in a repository section, and the common pull
  request template and `.vsconfig` are added. CODEOWNERS names the workflows and Dependabot on their own lines, as
  every repository's does; no path changes owner. Validated with `Tools/tests/Test-CodeOwners.ps1`,
  `validate-specs.ps1` and `Tools/Test-Changelog.ps1`.
- Draw native Mermaid diagrams directly on the editor or export surface. Keep inline-code chips on code and retain local diagram shapes and label backing.
- Measured what a flip-model `Present` returns on the Windows 11 baseline (RedHome register H-20, CV-6-08): on 25H2,
  flip-sequential and flip-discard swap chains returned `S_OK` while their window was shown, minimized, cloaked or
  hidden, and a blt-model control returned `DXGI_STATUS_OCCLUDED`. The window-hosting contract's statement that
  Windows does not return that status for flip-model swap chains now cites the record in
  `Measurements/FlipModelOcclusion_2026-11-19/`. Documentation and evidence only; behavior unchanged.
- Corrected the flip-model occlusion record (RedHome register H-20, CV-6-08). A second probe run adds a window
  covered by a visible child and by another topmost window: a flip-model `Present` still returned `S_OK` in every
  state. RedXe's renderer records `DXGI_STATUS_OCCLUDED` arriving when one of its own native child windows covered
  its swap chain, which this probe did not reproduce. The contract now says the status is not a usable occlusion
  signal for flip-model swap chains, instead of saying Windows never returns it. Documentation and evidence only.
- Moved the shared CI engine pin from `a094b2e` to `f965c79`, engine `main` today, with `Update-ProjectPin.ps1`:
  `.ci/project.json` and the workflow callers name the same full commit. This is this repository's step of the
  `RedHome` convergence wave (CV-4-04, CV-4-05) that puts every repository on one engine commit. Between the two
  commits the engine adds the shared changelog commands with their product shim templates (CV-5-01, CV-5-02) and the
  harness exclusions, and changes no workflow template. The pin also adds the agent harness paths `.codex/**`,
  `.github/agents/**`, `.github/copilot-instructions.md` to the prose exclusions, so editing them no longer changes
  native inputs (CV-6-01). Compiler-free checks pass; native qualification runs on `main` after merge.
- Planned the code-convention rows of the RedHome convergence register (CV-6-08) that move DxUi as section D-CV1
  of the remaining-work plan: device-loss results (H-19), Alt+Enter on HWND swap chains (H-18), `ControlHost`'s COM
  pointers (H-03), adapter selection (H-17), flip-model occlusion (H-20) and keyboard state under hidden self-tests
  (H-23), one pull request each. Plan only; no code changes.
- `vcpkg-install.ps1` keeps a complete clone of the pinned vcpkg checkout instead of a `--filter=blob:none`
  partial clone. vcpkg 2026-07-27 extracts each versioned port with `git read-tree` and `git checkout-index` in an
  environment that holds only `GIT_INDEX_FILE`; without `SystemRoot` that Git resolves no host, so a blob that the
  partial clone left on the server failed with "Could not resolve host: github.com". It started on 2026-11-18,
  when upstream `master` stopped carrying the `vcpkg-cmake` tree the baseline selects, and stopped every fresh
  restore on x64 and ARM64. The pinned commit is now fetched only when the default branch lacks it, without
  `--depth`, and a partial checkout left by an earlier version is completed in place once. The tooling test pins
  the clone, the fetch and the completion order.
- Every local skill description now says what the skill does and then when to use it ("Use when ..."), the form
  the shared `RedHome` skills already use, because an agent picks a skill from its description alone (`RedHome`
  convergence step CV-2-13). `consumer-integration`, `control-development`, `embedded-rendering`,
  `input-accessibility` and `win32-host` gain the clause, taken from each skill's own body; `build-dxui` already
  had one. Only the five front-matter descriptions change. `validate.ps1` passes; no build, test or product input changes.
- `format.ps1` now formats with the formatter CI uses and over the files CI formats. It takes clang-format from
  `Install-CiFormatter` in the pinned `.ci-engine` (22.1.3 today, under `.build/shared-format`) and selects the
  eight C and C++ extensions under the `formatRoots` of `.ci/project.json`, minus `formatExclude`. `-Check`
  still verifies without writing, and now lists every file that needs formatting.
  `Tools/Install-ClangFormat.ps1`, the second copy of the version pin, `-FormatterPath`, `DXUI_CLANG_FORMAT`,
  and the `PATH` and Visual Studio lookups are removed. `Tools` was outside the old local scope, and
  `Tools/ConsumerApi/ConsumerApi.Tests.Revision4.cpp`, its one unformatted file, is formatted: whitespace only.
  The build contract, contributing guide, getting-started page, tools index, and notices describe the new
  command. This is step CV-6-05 of the `RedHome` convergence plan (register D-02, D-05, D-06).
- Moved the shared CI engine pin from `766fd7e` to `a094b2e`, engine `main` today, with `Update-ProjectPin.ps1`:
  `.ci/project.json` and the eight workflow callers name the same full commit, and nothing else changes in them.
  This is the first step of the `RedHome` convergence wave that puts every repository on one engine commit.
  Between the two commits the engine adds local SDK build and binding guards and changes no workflow template.
  Compiler-free checks pass; native qualification of the new pin runs on `main` after merge.
- `.gitattributes` and `.gitignore` start with the common blocks that every RedSalamanders repository now
  shares, and `.editorconfig` is the shared file. The `.gitattributes` block stores text with LF and checks out
  C and C++ sources, PowerShell, and Visual Studio files with CRLF and Markdown, JSON, and YAML with LF; the
  repository's own lines follow it unchanged and still take precedence. No tracked file needs renormalizing:
  every file with CRLF or mixed line endings in the index is already `-text`.
  This is step CV-6-05 of the `RedHome` convergence plan (register D-03, D-04, and the `.editorconfig` part of B-12).
- Named the API 4 maintenance branch in `AGENTS.md`. The branch formerly called `ej/api4-maintenance-4cdf1ce5` is now
  `maintenance/api4` on GitHub, and a ruleset forbids deleting or force-pushing any `maintenance/*` branch. It stays
  for consumers that still lock API 4; `RedSalamander`'s `DxUi` lock pins a commit that only this branch holds.
  Consumers clone the whole repository and check out the locked commit, so the rename changes no restore, build or
  test input.
- Aligned agent guidance and dependency automation with the other RedSalamanders repositories (convergence step 1,
  planned in `RedHome`): `CLAUDE.md` is the same thin pointer to `AGENTS.md` in every repository,
  `.claude/settings.json` enables the shared `redhome` Claude Code skill plugin from the `RedHome` marketplace, and
  Dependabot now ignores `RedSalamanders/.github/*` so it stops opening one notice per shared-workflow caller; engine
  pins keep moving through `Update-ProjectPin.ps1` only. No build, test or product input changes.
- Reconciled the common workflow callers with the existing shared engine pin in `.ci/project.json` through
  the pinned engine's canonical generator, removing partial dependency-update drift without selecting a new
  engine version. Compiler-free CI configuration, workflow, scoped-planner and affected tooling checks cover
  the repair; native, interactive and platform qualification remain separate.
- Consolidated the shared `modern-cpp-wil`, `performance-resources`, and `spec-workflow` agent skills into the
  organization `RedHome` repository, retaining the six DxUi-specific skills under `.agents/skills/` and validating
  with `validate.ps1` and `Tools/Test-Changelog.ps1` (documentation/tooling only; native qualification unchanged).
  Shared-skill discovery names `../RedHome/AGENTS.md`, the package directory, and the clone URL while preserving
  local product authority.
  Skill/spec/dependency/port/build-matrix validators pass; the affected tooling gate remains blocked by existing
  workflow engine pins on `main` that diverge from `.ci/project.json`.
- Replaced three overlapping documents with one plan, `Specs/Plans/WIP/PerformanceAndMotion_2026-11-13.md`: what DxUi
  will do for better speed, higher frame rate, lower memory use and animation of every interactive change, with
  budgets `G1`–`G15`, assumptions `A1`–`A16`, 45 verified facts about today's cost, fixtures `FX1`–`FX14` and 92 items
  in waves `W0`–`W10`, each stating why, the change, its assumption, a measurable gate, its dependencies and its size;
  the one new control is `Expander` (`W5.15`). It carries only work that survived review; an appendix maps archived
  item IDs to the new items. The runtime efficiency study was first challenge-reviewed
  (`Specs/Plans/Done/RuntimeEfficiencyReview_2026-11-12.md`: every evidence-ledger row `E1`–`E84` re-read against
  source, 156 of 269 sub-claims holding as written; 123 of about 230 external citations fetched at their pinned
  commits, 85 confirmed; the asymmetric `Present1` design shown unnecessary against Microsoft's flip-model
  documentation) and corrected for fact; the study, the review and the frontier plan then moved to `Specs/Plans/Done/`
  as superseded records, and the smart features of the frontier plan are no longer scheduled anywhere.
  `Specs/Build/Build_ToolchainAndConsumption.md` and `docs/getting-started.md` now state the runtime minimum as
  Windows 11 version 25H2 (build 10.0.26200), replacing the Windows 10 baseline, and the contract records that hosted
  x64 qualification runs one build label lower, on Windows Server 2025 (build 10.0.26100), where unconditional imports
  must also resolve. Documentation only: no code changed and nothing was built or measured; the default presentation
  mode and every native gate remain open.
- Restore an absent historical paired-study engine by fetching only its exact pin when the hosted common reader has shallow history. Keep existing wrong/dirty engines fail-closed and both reader identities frozen; exercise the real shallow acquisition without compiling or benchmarking.
- Compare actual first-strong header text fragments before and after unequal table mirroring as well as outer cell rectangles, so an incorrect text budget cannot hide behind correct cell bounds.
- Prepare and retain the sample crash reporter's system PSAPI dependency before installing fatal hooks. This avoids first loading it while the reporter is suspending its own process for module enumeration; the original fatal-child exit, dump, and originating-stack checks remain required.
- Add shared session admission before explicit foreground batches so canonical Root and DxUi tests coordinate while the existing native lease retains consent, warnings, watchdogs and exact restoration checks. Ordinary noninteractive work remains outside that session lease; routing controls execute no foreground input.
- Re-audited the runtime efficiency and rendering quality WIP specification (`Specs/Plans/WIP/RuntimeEfficiency_2026-11-07.md`)
  from the ground up against `DxUi` (`4acabe0e`) and 15 external reference codebases (`longbridge/gpui-fast` `af019de`,
  `anomalyco/rune` `0ea75abe`, `makepad/makepad` `506ec051`, `microsoft/terminal` `5f7dc283`, `chromium/chromium`
  `301a3f2f`, `AccessKit/accesskit` `dea43841`, `microsoft/vscode` `75436fa4`, `xi-editor/xi-editor` `a2dea305`,
  `linebender/parley` `36f82852`, `rive-app/rive-runtime` `66a4fbf3`, `thorvg/thorvg` `22c20d62`, `DioxusLabs/taffy`
  `d0345bac`, `nicbarker/clay` `e6cc3694`, `ocornut/imgui` `abaca051` and clean-room `ppmpreetham/BUI` `ae284781`),
  expanding the verified evidence ledger to `E1`–`E84`, scenarios to `S1`–`S20`, and phases `P0`–`P8`, `V1`–`V8` and
  `B1`–`B6` across controls, host/DirectComposition/waitable-swap-chain & asymmetric `Present1` safety, typography,
  monotonicity-aware `MeasureCache`, piece-tree/split-CRLF/semantic documents/math/diagrams, bitmask-slab UI Automation,
  re-entrant TSF IME/clipboard and inline struct memory; validated with `validate.ps1`, `format.ps1 -Check`,
  `Tools/Test-Changelog.ps1 -Base origin/main` and `Test-Changes.ps1 -Explain`, with owner confirmation of `D3` and
  `D5`–`D12` and all native implementation/counter/parity gates remaining open.
- Align scoped validation guidance with the existing hosted Release adapter, which already selects two ordinary workers. Keep local defaults, preflight, performance and foreground serialization explicit; actual native campaign acceptance and paired performance evidence remain separate.
- Preserve historical engine pins in paired diagnostics while binding both the actual side and common reader inputs, refusing changed or incompatible evidence and retaining default qualification and production gates.
- Use the pinned shared CI engine's private per-child compiler metadata services for hosted native execution.
- Seeded and restored the owned physical pointer for each fresh modal state-probe menu attempt, preserving readiness and foreground-retry assertions and their existing deadlines.
- Add explicit local Release SDK snapshot capture with exact built dirty-source/library provenance, complete input barriers, immutable shared storage and producer lease release before consumer handoff. Share existing SDK byte staging without changing its integration props or qualification gates. Candidate application linking and native qualification remain pending; synthetic tooling controls grant no product or SDK acceptance.
- Aligned local SDK snapshot ABI capture with ordinary packaging's native MSBuild host selection, preserving original library provenance and strict consumer toolchain matching.
- Added an explicit local-only Release library build role for dirty separate DxUi sources, preserving pinned SDK refusal, source/API compatibility checks and native input ownership.
- Read historical SDK source engines through the current tooling's authenticated reader when the old
  engine predates that module, binding both exact engine identities without changing source pins.
- Add the frontier WIP plan (`Specs/Plans/WIP/Frontier_2026-11-11.md`): a challenge review of the runtime efficiency
  plan, its reference libraries and `DxUi` at `0fe99c4a`, with budgets `B1`–`B12`, moves `F0`–`F8` (work truth,
  retained Direct2D command-list scene, regions, frame clock, compositor layers and pointer input, properties,
  semantics platform, scale and a conditional owned GPU backend), smart features `K1`–`K12`, a triage of every
  `P`/`V`/`B` item and decisions `FD1`–`FD10` (all confirmed except `FD4`, composition by default, which waits for
  the `F0.9` presentation-mode comparison). Under `FD8`, remove the `BUI` review and every `BUI` file, line and
  commit citation from the runtime efficiency plan; each `B` item now names its independent permissive or Microsoft
  source. Plan only; no code or contract change.
- Bind local build and test reuse to the actual pinned CI engine inputs, refusing missing, modified or mismatched engine checkouts while preserving the existing local and main gates.
- Service synchronous setup callbacks while accessibility workers publish readiness, retaining the original
  500 ms startup, 50 ms pending and two-second dispatch assertions. Retire the RangeFromPoint worker before
  reporting its captured observations, and cover withheld readiness with the real provider operation.
- Coordinate pinned vcpkg checkout/bootstrap changes and platform installs so concurrent
  architecture restores cannot clone or replace shared tooling under an active installer;
  retain parallel platform-private installs and never terminate another owner.
- Add the explicit versioned SDK producer-reference option through the reviewed shared controller. Preserve legacy production, every native SDK gate, exact application pins and independent consumer admission.
- Use the reviewed shared SDK controller that selects native MSBuild and explicitly
  preserves the producer compiler host during final ABI metadata acquisition;
  keep original dependency pins, qualification gates and disabled qualified transport.
  Isolate direct OLE fixtures from inherited worker-thread modifiers and retain an
  explicit Alt-refusal control without taking focus or changing product input rules.
  Preserve descendant-launch failure details in private-desktop launcher self-tests
  without changing timeout bounds, containment rules or acceptance assertions.
- Add the optional isolated native shadow caller and exact shared-engine admission tooling while retaining current required checks, local coverage and production qualification.
- Retain independently passed scoped tooling before a later native failure, so an
  identical continuation does not repeat completed validators. Keep complete input
  checks, failed-run revocation, instrumentation isolation and native/foreground
  obligations; no failed native batch becomes a pass.
- Align CI callers with the reviewed qualified SDK distribution controller while retaining same-run library reuse, native tests, SDK smoke checks and immutable historical producer identities.
- Added the indexed WIP handoff plan (`Specs/Plans/WIP/ExplicitStateMachines_2026-11-10.md`) cataloging internal explicit state-machine refactors and interaction/lifetime bug fixes across `src/` and `Tools/` with zero public ABI changes.
  Validation: `validate.ps1`, `Tools/Test-Changelog.ps1 -Base origin/main`, and `Tools/Invoke-ProjectCi.ps1 -Phase Static`.
- Add an explicit main-only SDK-input producer for the three unchanged application source pins, with independent native x64/ARM64 selection, canonical byte checks and every existing extracted-SDK gate; application consumption and native acceptance remain separate.
- Build the selected native target union for affected and explicit suite runs, including the benchmark, sanitizer detector and desktop helper dependencies. Validate evaluated references and required outputs, bind receipts to actual target coverage, retain full-build obligations and revoke prior proof after failed builds. Default full solution and production roles remain available.
- Reuse exact Release SDK library/PDB inputs from the successful hosted regression attempt after verifying complete source, dependency and evaluated-toolchain provenance; rebuild when absent or incompatible, revoke failed records, and retain all extracted-SDK checks and both architecture gates. Library-only inputs grant no native test or Full result.
- Publish native-checked SDK inputs into the shared immutable byte store and retain reader leases with complete before/after input and payload verification, without reusing product test results.
- Acquire complete pinned SDK input identities independently of checkout-derived build/test receipt metadata, preserving all native profile, source/dependency/toolchain and mutation checks.
- Expose bounded parallel suites through affected testing, retain serial performance/foreground execution and bind the scheduling option into reusable native evidence; hosted concurrency remains unchanged pending native comparison.
- Adopt owned-prose exclusions and run compiler-free planner controls in PR checks. Isolate simulated local child environments while proving hosted CI refuses local iteration baselines; preserve native gates and historical artifact identity.
- Build and package reviewed immutable DxUi sources with current governed tooling, exact historical API/license recipes and source/tooling/library provenance; retain isolated output ownership and all native SDK gates without changing consumer pins or granting test results from cached inputs.
- Reuse exact successful local filter/watchdog verification for up to 24 hours, with source, binary, dependency, host and environment checks; keep Full and hosted preflights fresh and revoke reusable success on failure or mutation.
- Acquire the complete native build-property set in one evaluation using an owned response file, preserving every property and profile check while reducing repeated build-engine startup during validation.
- Reuse a successful local affected iteration for subsequent edits in the same profile, with byte-verified source/index, dependency, compiler/SDK and output boundaries. Keep cumulative Full, PrePush and foreground obligations, force fresh Full harness verification, revoke old state before reruns and refuse competing test operations in the same profile. Treat runtime Markdown fixtures as native inputs and retain the canonical preflight's build/desktop ordering checks.
- Keep DirectWrite's internally handled overhang-formatting exceptions inside the existing native-call boundary, preserving HRESULT refusal and observation of subsequent SDK work; the maximum-document geometry regression remains required.
- Adopt the shared ABI-indexed vcpkg fallback cache and manual native dependency caching while preserving compiler-free PRs, exact dependency pins and native qualification gates.
- Run the complete hosted Release regression with two independent non-foreground suite workers, preserving per-suite evidence, serial foreground/preflight/performance and every existing gate; native architecture acceptance remains campaign-specific.
- Strengthen native rich-text scrolling coverage by checking the published visible source range before caller refresh; live bounding rectangles alone cannot detect a stale accessibility snapshot. Retain the earlier passing mutation experiments separately from negative evidence.
- Clarify the exact-pin diagnostic API boundary and retain the capability-based script/color-glyph fallback.
  Existing diagnostic declarations and runtime behavior are unchanged; source-specific platform qualification
  and each application's adoption remain separate.
- Add a task-oriented Markdown editing guide, document child-window text-layout notifications, correct the pinned Mermaid corpus summary and link current evidence packets while preserving their qualification limits.
- Record a private all-ref/worktree-head history scan and evidence-bound metadata-candidate review without changing public history, visibility or scanner rules.
- Correct stale rich-text implementation and active-plan references, distinguish immutable task syntax from
  checkbox editing, and document selection-transforming quote/code insertion in the design guideline.
  These documentation changes preserve existing rendering and gallery pixels.
- Record the runtime efficiency and rendering quality plan in `Specs/Plans/WIP/RuntimeEfficiency_2026-11-07.md`:
  the 7 November `longbridge/gpui-fast`/`anomalyco/rune` study, red-team reviewed on 8 November 2026 against
  `a7f276c` and `fb8cf94`. A 45-row evidence ledger removes draft items that were already closed (`EDIT-01`,
  `RENDER-01`/`02`/`05`/`14`, `SEM-02`, `MD-05`..`07`) or refuted (linear brush scans, per-icon WIC factory,
  `TagPicker` concatenation, the unsourced 6.10 ms menu step), corrects misread reference mechanisms, and flags the
  unproven `FLIP_SEQUENTIAL` partial-present assumption for a truth test before any reliance. Every item is gated on
  deterministic work counters and an incremental-versus-fresh WARP oracle while paired timing stays advisory. The
  plan orders phases P0-P8 and a measured visual track V1-V8 (springs, OKLab transitions, device-pixel hairlines,
  analytic shadows, DWM/self-blur popup materials, smooth scrolling, real connected animation, text glide
  stability), plus a clean-room `ppmpreetham/BUI` (`e8126ca`) review section (`B1`-`B4`, GPL-3.0 boundary,
  visibility-latched media clocks, per-corner radius masks and numeric scrubbing). D1, D2 and D4 are retained;
  revised D3 (one API revision 6 bundle, slab lifetime handle withdrawn) and new D5-D10 await developer
  confirmation. Plan only; no library, test or tooling behavior changes yet.
- Preserve capacity and unsupported causes when native math and diagrams fall back to exact source, with diagnostic identity, immutable-publication and local-isolation regressions.
- Exercise credential-helper exit and output drainage with native local commands under the unchanged two-second deadline, retain failed helper results, and distinguish update advice from source-bound consumer qualification.
- Strengthen earlier Grid, Tree, embedded capture, RTL table, native read-only key and UIA scroll regressions with direct behavior assertions; document borrowed-model retirement and the API-5 fatal-allocation contract.
  - Reconcile native TSF capacity and quoted-file-paste coverage against the current API-5 source, and distinguish directed review evidence from historical aggregate suite results.
- Reconcile RedPrism and RedXe's explicit API-4 main adoption and RedTilde's current API-5 candidate, preserving each consumer's separately owned qualification gates.
- Adopt architecture selection for manual diagnostic qualification through the reviewed shared CI engine; preserve the complete two-architecture production gate and explicit compilation-only delivery scopes.
- Strengthen rich-text regression oracles with signed-area route intersections, independently counted CF_HTML bytes, an immutable Chromium producer vector, actual private HGLOBAL publication checks and exact-size truncated MATH buffers whose boundaries can be checked by ASan. Keep oracle-quality and physical/performance acceptance distinct.
  - Add a fixed-seed adversarial Markdown, diagram and math corpus with retained UTF-16 inputs, bounded cooperative progress, cancellation/publication checks and independent structural bounds.
  - Reconcile usage text with implemented admission bounds and counted-NUL software support while retaining native/physical and performance acceptance limits.
- Keep DirectWrite's internally handled lazy-formatting exceptions inside the audited native metrics boundary, preserve checked HRESULT refusal and add a 65,536-code-unit source/caret regression. SDK exceptions and escaping native exceptions retain fatal diagnostics.
- Suppress the native window's legacy IME association while a masked field owns logical focus, restore the exact application context on unmask, blur or detach, and preserve replacement and sibling associations. Defensive TSF stores report read-only password metadata without exposing secret text or write access. Add unchanged-object counterexamples and non-activating metadata/context regressions; physical IME and platform qualification remain separate.
- Record exact-source hosted native Debug, Release and ASan acceptance for the API-5 input-state corrections on x64 and ARM64, including original artifact/payload and inner SDK byte verification. Later code, physical input, paired performance and consumer adoption remain separately qualified.
- Retire the module-owned animation window when its last native host detaches, before failure-host uninstallation
  and thread-local destruction. Preserve sibling subscriptions and the warm cache while hosts remain attached,
  and defer destruction during a timer callback. Add public-consumer shutdown and callback-retirement regressions
  and document the native host and failure-owner lifetime contracts.
- Preserve NumericStepper typed edits through value-binding echoes, cancel previews before external replacement,
  allow keyboard expansion when every Grid group is collapsed, and cancel unavailable drag owners through nested
  ScrollPanels. The denied-publication test helper preserves its exception and explicitly exits failed after cleanup.
  Tests cover terminal notifications, RTL expansion and callback retirement; native qualification
  and the remaining parent-plan gates are recorded with the source-bound closeout.
- Preserve and report failed tooling fixtures for diagnosis while cleaning successful cases; a real child-process counterexample checks the original bytes, aggregate failure and successful cleanup behavior.
- Isolate checked native content-preparation failures to the failing control so healthy siblings keep rendering. Cache each failed episode until explicit content/bounds or resource/typography changes, report it once and cancel gestures crossing unavailable content; preserve the embedded HRESULT and fatal unexpected-exception contracts. Native source/idle/actual-pixel/recovery regressions retain a source-bound failing baseline.
  - Reconcile the current rich-geometry contract with API-5 fatal diagnostics, archive the original-member-verified local qualification, and close the stale performance-summary item against its already merged regression evidence.
- Run the native menu-bar destruction scenario through the existing bounded foreground-held fixture, retain activation/lifetime diagnostics and report failures after owned-window cleanup; preserve the original popup and destruction assertions.
- Distinguish the SEH filter's live capture stack from the original exception context in consumer failure qualification; retain the independent exact-image/PDB dump unwind requirement for the original throw site.
- Diagnose long-checkout native fixture failures: refuse an overlong MSVC bootstrapper path before download or launch, stage evidence-fixture compiler resources in a compact owned directory and verify exact worker bytes at the tested profile path. Retain the failed aggregates and independent counterexamples; both setup entrypoints pass 15 cases and the 180-character evidence root passes 58 checks without claiming arbitrary long-path support.
- Publish semantic UIA Toggle and Expand/Collapse state changes from source-matched successor peers, with bounded pre-mutation admission, stale-action cancellation and marshalled embedded delivery. Retain real-client baseline failures and candidate passes; deferred final test observations now drain retained UIA state and still return failure instead of bypassing cleanup with immediate exit.
- Preserve inline-frame progress when verifying ARM64 failure dumps, retaining exact saved-context, PDB, named-origin, PAC and frame-budget checks. Original YAML and retired-projection dumps fail with the old guard and reach their origins with the corrected guard in a bounded offline diagnostic replay; fresh hosted native acceptance remains required. Create the menu cursor fixture's owned obstruction before opening its transient popup and retain exposure-failure diagnostics. These nonvisual test/build changes do not change gallery pixels.
- Disable incremental linking in the public ASan consumer targets and reject conflicting global overrides before compilation, correcting the original ARM64 LNK4300 qualification failure. Effective MSBuild tests cover all six consumer profiles without repository inheritance and both missing-import and command-line conflict controls; fresh native consumer qualification remains required.
- Keep Source-mode text geometry incremental with custom line spacing using prepared document line baselines and matching target-DPI snapping for drawing and queries. A one-character edit in the 59,000-unit fixture rebuilds 1,062 units and reuses 55 chunks; regression coverage preserves exact 1.65-pitch geometry and pixels and adds 54 exact WARP pairs without changing mixed-style Rich compatibility.
- Expose RadioButtons headers as the UI Automation Group Name, with explicit-name precedence and associated-label fallback. Refresh effective Name changes for native and embedded hosts, preserve group/choice identity and selection, and suppress unchanged-header invalidation; regressions cover client events, retained providers and detach.
- Expose only the cursor fixture's owned menu popup without activation when hosted consoles enter the topmost band. An owned obstruction exercises setup while the existing real point-ownership, cursor, lease and unexpected-skip assertions remain enforced.
- Keep native qualification failures diagnosable with bounded actual compiler/linker records, original relocated-consumer build logs and member-verified generated sources/images/PDBs/dumps. Preserve zero-warning admission, archive file/byte bounds and earlier failures; add independent missing-detail, counting, capacity, reparse and no-overwrite controls.
- Retain failed saved-context unwind progress and native ARM64 function-table details, and allow a bounded documented frame-pointer retry from the untouched saved context when the standard walk cannot reach the origin. Wrong-thread/IP/absent-origin controls and exact named-origin/module/PDB/PAC requirements remain enforced.
- Reuse unchanged native images and math across image completions/animation snapshots; resolve automatic paragraph direction from authored text, retain list/footer prefixes on definition and callout headers, and classify supplementary letters/digits consistently for word visitors and native/UIA navigation. Add independent retained-baseline regressions and keep platform, consumer and performance acceptance source-specific.
- Refuse final state-note geometry crossed by routes or edge captions, retaining exact editable source, and share identical styled edge captions within each prepared diagram generation. Independent regressions cover note collisions and 512 expanded edges, reducing matching DirectWrite layouts from 512 to one while preserving style distinctions and work budgets.
- Keep D3D11 device creation inside the audited native exception boundary so driver-internal handled exceptions return their original HRESULT; preserve hardware/WARP fallback and optional debug-layer retry, with a retained fail-before/pass-after regression and separate native platform qualification.
- Preserve the visible source line when zooming and the viewport when toggling a disclosure, reuse unaffected disclosure geometry, and let explicit caret movement supersede pending view anchors. Offscreen WARP regressions cover both text views, source replacement, notifications and geometry reuse.
- Refresh native composition overlays after metadata-only imports while retaining prepared commands and source geometry. Let hosts handle read-only editing chords and their Shift aliases. Make optional punctuation pairing respect Unicode word context and type over matching closers without a source/history edit; retain deliberate selection wrapping.
- Resolve missing CIM process paths with direct inspection before judging build-output use. Ignore confirmed exited observations, preserve fail-closed live-process refusals with PID diagnostics, and keep unrelated configurations and worktrees independent without terminating applications. Include the helper in the paired benchmark's build-input scope and import-closure regression guard.
- Label performance metrics as unassessed when policy admission withholds every verdict, preserving the inconclusive result and original refusal reasons instead of implying that no regressions were found.
- Admit and verify the owned descendant before testing timeout and bounded pipe drains, cover delayed parent startup, and release the exact surviving holder cooperatively while preserving the production measurement and post-exit drain limits.
- Make the tooling timeout fixture tolerate ordinary PowerShell startup under native build load while still timing out its real stalled child. Verify the exact failure, continuation and survival of an independent same-name process; keep production watchdog deadlines unchanged.
- Address task commands at the actual first paragraph, preserving empty marker lines, indentation and LF/CRLF/CR. Refuse ambiguous task unwraps, sibling moves owning a parent's opening marker and paragraph moves that would change Markdown structure. Reject unpaired trailing footnote-label escapes; retain valid blank-line display math while removing its unreachable check. Commands preserve atomic source, selection and undo history.
- Verify native ARM64 fatal-child dumps with PAC-aware DbgHelp unwinding while retaining original-thread, context and exact-PDB checks. Preserve profile failure evidence even when native preflight fails; stream matching executable/PDB bytes into member-verified compressed archives without staging full PDB copies or disturbing an active profile.
- Derive semantic diagram allocation scenario totals from the executed source array and use one shared bound for geometry execution and reporting. Preserve original stale-label logs as historical evidence rather than changing their recorded results.
- Capture script/color target capability before semantic staging retires its raster, preserving native mixed script/emoji paragraphs on capable targets and the existing unsupported-target fallback. Verify actual WARP/WIC capability and pixels, bounded admission queries, cancellation, checked failures, warm drawing and an unchanged compiled counterexample with six zero-warning builds, 66 x64 suite executions, actual ASan and source-bound archive/gallery records; native ARM64, physical, consumer and formal performance gates remain separate.
- Preserve native filter-preflight child output, arguments, exit and executable identity before wrapper assertions, with an owned-process regression; retain the original unexplained ARM64 Grid preflight failure separately from later qualification.
- Prefer Unicode text when text and bitmap clipboard formats coexist, with an explicit image-first application policy, one ownership attempt, source-preserving refusal and native/embedded regression coverage.
- Include libfyaml 0.9.4 in paired library source fingerprints so vendor-only changes distinguish named trees; add focused fingerprint coverage and bind the proposed review target to the current judge bytes. The policy stays unqualified and its numerical rules are unchanged. Final validation remains pending.
- Exercise native text-store fatal callbacks through a headless logical target under the child activation guard, while retaining the attached-window reentry and foreground scenarios.
- Keep crash evidence distinct across reused process IDs by including process creation time in the example host's directory key; preserve earlier reports and verify the new dump against the held child handle.
- Verify the editor-cosmetic implementation's hosted native x64/ARM64 Release suites, assertion probes and production SDK packages against all original artifact and canonical receipt hashes; retain later clipboard, Debug/ASan, physical-input and performance gates separately.
- Integrate text-first clipboard preference with the API-5 failure-host contract and retain both source-specific cohorts. Verify six zero-warning combined-source builds, 66 noninteractive x64 suite executions, real ASan detection, 680 original compiled inputs, all original native/run archive members and regenerated gallery provenance; native ARM64, physical interoperability and product adoption remain separate.
- Reconcile API 5 failure handling with current editor, parser, diagram, image and deferred-input behavior; preserve checked refusals and fatal original-context callbacks, including direct TextField input and temporary diagram staging. SDK license verification now retains both private YAML backend notices alongside the matching compiler PDB controls.
  - Return inline-code layout interface-query failures through the checked HRESULT channel with WIL's nonthrowing query helper.
  - Verify the SDK notice catalog and both extraction checks in scoped tooling, and document both public API fixtures.
- Close API 5 library implementation and x64 qualification with six zero-warning builds, 78 suite executions without skips, clean-pin module/fatal-context fixtures, real ASan probes and isolated SDK/PDB/header/license checks. Publish the exact tested migration pin and retain the accepted construction costs, failed receipts, native ARM64 deferral and open formal performance/product qualification.
- Integrate independent viewport cosmetic preparation with API 5 checked failures: retain usable content and prior ink on expected refusal, preserve checked mapping errors, and keep unexpected C++ exceptions on the host fatal path.
  Cover source-ink cancellation, both mapping endpoints, replacement, clear and capacity identity, and exact multi-block viewport results. Clarify the migration and YAML budget-refusal contracts; final current-source runtime qualification remains pending.
- Specify checked nonthrowing failure results and host-owned fatal diagnostics for unexpected C++ exceptions, including bad_alloc; reconcile conflicting recovery requirements and record the unimplemented runtime/test migration with original-stack and dump acceptance.
- Introduce API 5 with application-owned fatal diagnostics, checked control-object allocation and explicit input results; restore the `Separator` noexcept declaration and require scoped direct construction. Failure protocol 2 preserves exceptions handled inside audited native calls, captures escaping exceptions before unwinding, and keeps accessibility retirement registered until retained state drains. Direct input callbacks preserve their originating failure frames. Retired accessibility identities remain available for native cleanup; registration reentry cannot queue a retired control's event, and the registering STA remains alive through final revocation. The process-owned shutdown example drains outstanding releases before COM teardown. SDK packages carry the matching compiler PDB and verify extracted linking with the producer PDB inaccessible, including a missing-packaged-PDB negative control. Fatal-child diagnostics capture owned standard streams and bounded live hang evidence. ASan allocation-fatal qualification preserves its existing sanitizer-owned dump, with full-memory reader coverage and a distinct new-handler classification. Broad native, performance and consumer qualification remain open in the migration plan.
- Keep editor frames and input usable while optional code/source colouring, line numbers and whitespace marks prepare. Bound guides and tokenizer callbacks to visible geometry, retain complete publications, and index immutable source line coordinates. Add ready-frame, viewport, maximum-row, Unicode, allocation-retry and independent snapshot-coordinate regressions.
- Reject structured compiler-process exception dumps before build attestation or green output, even when MSBuild reports zero warnings and errors. Add clean-footer, node-prefix and ordinary-text regression fixtures and document the acceptance rule.
- Record source-bound hosted Release acceptance for parser scan bounds: all seven jobs, 23 x64 and 21 ARM64 suites, assertion probes and both production SDK smoke checks; retain fifteen independently verified artifact wrapper digests and the exact implementation boundary.
- Keep fake MSVC negative cases and run-evidence hard-link setup within Windows path bounds in long checkouts, using compact owned fixture names. Preserve unique run isolation, paths-with-spaces coverage and all independent long-Unicode, identity, stream and read-only assertions.
- Let standalone display math interrupt lazy quotes/lists and table rows consistently. Bound repeated malformed HTML, link-destination and table-reference scans with fixed leaf facts, a 32-level destination limit and cheap table admission; preserve literal source and add independent failing-then-passing block and logical-work regressions.
- Preserve a pending UTF-16 lead across VK_PACKET and bare modifier transitions in TextField, editable ComboBox and RichTextEditor. Keep navigation/editing cancellation and publish a complete scalar as one undoable transaction. Add owned-window WM_KEYDOWN/WM_CHAR/WM_KEYUP and supplied-device dispatch replays, all modifier variants and notification/history checks without acquiring desktop focus or injecting OS input.
- Preserve literal text between autolinks, recognize YAML/TOML front matter again when tracked edits cross document start, and accept CR-only or mixed YAML line endings without changing source. Keep private YAML checks and tag-cache allocations inside the bounded parse context in every build configuration; add independent HTML, fresh-parse, line-ending corpus and allocation-failure regressions.
- Let word Backspace/Delete cross a former source-edit interval and retire stale presentation, matching ordinary grapheme deletion and natural caret navigation. Indent rendered nested code after parser-owned quote/list prefixes in one exact source transaction. Classify UNC and authority-bearing file image destinations, including relative images under a UNC base, as permission-gated NetworkFile requests; opt-out cancels/evicts them without exposing a local-file path or starting network I/O. Add shared native/embedded source-history and native synthetic-provider regressions.
- Add an owner-thread rich document exchange that preserves independent source, selection and Undo/Redo histories for application workspaces, declines active previews atomically and retires stale equal-revision semantic bindings.
- Correct class relationship direction independently of inheritance/diamond markers, compact acyclic pipeline ranks and separate plain join attachments. Anchor mathematical accents to visible ink, strengthen dots, smooth wide tildes, share nested-matrix row metrics and size delimiters to content. Aligned/gathered cells retain display style while substacks use centered script-style subarrays; exact source and semantic relationships remain authoritative.
- Bind paired benchmark input discovery to its exact imported scoped-testing module instead of an ambiguous process-wide module name. Retain the hosted pre-measurement failure and add a failing-then-passing two-checkout module-collision regression; no performance verdict is inferred from a build refusal.
- Add shared selection-to-quote/code-block insertion with exact source, EOL, direction and undo/redo preservation; keep selected text intact on refusal. Defer embedded preparation wakes until input completes and guard TextField, ComboBox and FormField continuations after retirement. Six zero-warning builds, 57 noninteractive suite executions and real ASan detection pass; original sanitizer failures are retained and consumer adoption remains separate.
- Record the selected natural source navigation, text-first paste with application image priority, and network-gated image URL policies; implementation remains tracked in the active plan.
- Include the full Unicode and WHATWG data notices in SDK ZIPs, fix packaged license links, and verify the exact license set and file hashes before and after extraction.
- Record successful native x64/ARM64 Release qualification, assertion probes and byte-verified SDK ZIP smoke at main `ab850a40`; reconcile RedTilde's repaired main gate while retaining physical, other-profile, performance, licensing and consumer-migration work.
- Blend diagram arrow-label backgrounds into their canvas when contrast permits, stage minimal neutral contrast fallbacks, and preserve note/group/selection surfaces without paint-time layout or resource creation; retire retained label brushes with their layout before a later source revision.
- Add shared quote/callout inner margins and source-aware native coverage, make Mermaid sequence-label staging recover from injected Debug allocation failure, and consolidate historical planning into one remaining-work owner with preserved evidence and qualification gates.
- Use effective foreground ink for default native diagram connections, arrowheads, lifelines and outlines, including Subtle and high contrast; retain separate decorative Markdown borders, authored palettes and explicit export stroke behavior. Add an offscreen editor pixel regression for Light, Dark, high contrast and warm resource reuse.
- Expand native Mermaid sequence diagrams with actor figures and plain aliases, chronological left/right/over notes, bare message numbering and solid/dotted messages without arrowheads; directionless flowchart headers default to top-to-bottom. Preserve exact source, bounded preparation and allocation-free drawing. Add parser, geometry, raster, semantic-order and resource regressions plus a gallery sample. Broader platform, physical input and performance-policy qualification remain separate.
- Keep styled Mermaid labels within their decoded text, separate ER/class relationship ports and cardinalities, remove duplicate unordered-task bullets, and use foreground ink for code language badges and line numbers; retain exact source and bounded native preparation.
- Reserve label-aware inter-rank space and route adjacent labeled Mermaid links through it, including ER cardinalities. Add horizontal table-cell and inline-code text insets, theme accent ink for task markers, and optional source-preserving `strikeCompletedTasks` presentation. Keep native glyph metrics, source mapping, history, high contrast and bounded warm drawing intact; add geometry/raster and consumer regressions.
- Complete the DxUi WIP delivery review, bind source-specific native, SDK and compatibility evidence, archive the reviewed plans, and preserve shared qualification limits.
- Correct the Tree control guide's single-click invocation and icon-text formatting, and remove a repeated accessibility sentence.
- Stage tab header path and palette resources before painting and reuse them across unchanged frames.
- Prepare tab title measurements and header geometry before drawing, including after host transfer and overflow scrolling.
- Retain complete SDK consumer and warning-control build summaries so the strict zero-warning gate can validate real compiler output.
- Exclude table frame padding without visible text or caret lines from rich visible-range queries while preserving visible atomic-object source ownership.
- Report a retired RichText semantic child as unavailable when its publication changes during provider creation; reserve out-of-memory for allocation failure.
- Exercise native and embedded rich accessibility snapshot recovery after an injected font-family SDK HRESULT failure.
- Keep uncommitted rich-text composition previews out of undo and redo history, restoring entry history on cancellation and on superseding edits.
- Preserve the generated column separator after a table cell ending in a native HTML line break, while retaining ordinary paragraph break behavior.
- Clarify implemented rich-text status, sample DPI behavior, lexical network-path policy and same-client paste-transform discovery.
- Make the concurrent rich-document snapshot test rendezvous on each owner revision so reader observations occur between actual edit and history operations.
- Reuse completed raster image bitmaps during width-only rich text reflow on the same target and resource generation, while rebuilding them after target or epoch changes.
- Extend rich-text raster qualification with math and diagram DPI, direction, and palette pixel oracles.
- Preserve rich heading preparation and UIA line/rectangle queries under injected allocation failure in MSVC Debug; correct composition, range-query, math-limit, accent, heading-outline, diagram-capacity and cooperative device-recovery test oracles while retaining exact source, undo, placement, retry and rendered-frame assertions.
- Retain glyph overhang in semantic paint culling so ink remains visible at viewport boundaries without changing logical hit or source ranges.
- Size native and embedded styled-math test viewports in DIPs so their unclipped height and caret oracles remain valid at each DPI.
- Avoid a second full decoded pixel copy for identity-oriented rich text images while preserving atomic publication and cancellation.
- Cover the shared native-object and decoded-image limits with mixed math, diagram, and image admission and width-reflow lifecycle checks.
- Preserve each reference definition and following paragraph's physical container prefix when splitting Markdown source blocks.
- Expose radio groups as UI Automation selection containers and report unfocused prepared-tree expansion actions from their own items.
- Record the 2 November production review of the five-day delivery (`a0f67fd3..6df17007`, PR #159) in
  `Specs/Plans/Done/ProductionReview_2026-11-02.md` with per-area verified findings, red-team verdicts, corrected fixes
  and regression tests, and the developer's Wave 0 decisions: deferred embedded wakes (D0), cosmetic preparation that
  never gates a frame (D1), per-element failure fallback (D2), redaction plus a coordinated history rewrite (D9) and
  publication of the API3/API4/SDK qualification branches (D10, done). Review only; no library, test or tooling
  behavior changes. The embedded TextField use-after-free (P0), the release-blocking P1 items, the history rewrite and
  the earlier-review closure gaps remain open in that plan.
- Preserve keyboard focus in an open submenu when Windows delivers a stationary pointer move to an ancestor; genuine pointer movement continues to transfer hover ownership.
- Make menu direction tests establish their keyboard submenu precondition and retain popup-state failure diagnostics.
- Preserve math values and footnote references in test-only Markdown serialization, with independent profile and escaping expectations.
- Check table-cell staging at its actual block-recognizer boundary rather than relying on a fixed parser turn count.
- Preserve both source units of an escaped table-cell pipe in inline ranges, including code spans, so source ownership and adjacent text remain continuous.
- Exercise Markdown and Mermaid generator inventory and expectation guards with isolated malformed inputs and fixture-only updated hashes.
- Bound angle-autolink recognition at the first invalid character and cover repeated rejected prefixes with a linear-work oracle.
- Match pinned CommonMark and GFM behavior when a lazy paragraph encounters an unmatched quote and a list or HTML opener.
- Cover JPEG EXIF rotation with a real WIC APP1 query and a pixel oracle derived from the same unoriented JPEG.
- Verify that short and over-capacity inline double-dollar openers both retain literal source without becoming inline math.
- Keep cancelled or suspended image requests out of the failed-source count while preserving real decode failures and pending request ownership.
- Report actual image preparation candidate visits separately from geometry block work.
- Keep embedded Grid accessibility available through paint-only changes while refusing unprepared geometry before and after model callbacks.
- Match the pinned GFM table parser when a delimiter follows a multi-line paragraph, preserving the preceding paragraph and original container prefixes and line endings.
- Match the pinned GFM 0.29 uppercase declaration-block rule while retaining later CommonMark and RichMarkdown behavior.
- Keep otherwise decodable JPEG and TIFF pixels when optional EXIF orientation metadata is malformed, while preserving out-of-memory failures.
- Preserve embedded logical text focus through hide, zero-size and device recovery while retiring prior composition and input tokens.
- Correct the supplied-device sample's text-service and pointer routing: avoid unrelated-message and pending-turn source refreshes, forward owned mouse leave, notify moved geometry, preserve replacement capture, and prove routing on a hidden window without focus changes; document that surface preparation also mutates the borrowed D3D pipeline.
- Cover exact mixed line endings and undo through the embedded RichText application clipboard adapter.
- Reject uncached embedded Grid accessibility materialization while its prepared surface is incoherent, preserving the last published snapshot until preparation succeeds.
- Preserve reusable geometry during transient input previews and align rich clipboard Cut with semantic deletion while keeping exact copied source.
- Keep archived delivery evidence within the 150-character checkout limit while preserving every original receipt byte, hash and source-path record.
- Preserve structured clipboard file lists as quoted literal source when a path exceeds the reference parser's component budget.
- Add a source-pinned consumer upgrade guide covering delivery changes, API 3/4 migration, rebuild and validation, optional host features and rollback; refresh stale file-drop and handoff descriptions. Documentation only; native code and gallery pixels are unchanged.
- Compile RichMath independently in the exact-pin consumer fixture and guard the public-header list against regression.
- Preserve the child publication exception and process wait observations when the consumer qualification negative fixture fails its existing closure bound.
- Remove a code-span wrapper when visual deletion covers its complete normalized body, including newline padding and nested container prefixes, while preserving exact undo source.
- Clarify that Waves 0-2 own the consumer pin prerequisites and DX-1 remains a
  follow-up, reconcile the rich-text audit citation counts, and define active plan
  status labels in `Specs/README.md` with the WIP index linked to that authority.
  Documentation changes only; remaining folder repairs and native, performance
  and consumer qualification stay open.
- Reconcile the DxUi WIP reviews against current source and repair menu focus/timer ownership, rich-text source insertion and TSF limits/status, Grid/Tree model and geometry updates, capture cancellation, layout metrics, parser admission and native device-loss recovery; retain source-bound validation and unfinished feature/qualification gates in the delivery plans.
- Strengthen the native child-tree mutation regression by isolating host repaint requests from device-loss and unrelated window invalidations; native qualification remains pending.
- Select the wiki hyperlink by its UI Automation role when testing link activation, including a same-named parent paragraph.
- Propagate UTF-8 codec allocation failures, including empty results and heading-fragment decoding, without Debug STL move termination; focused Debug fault probes passed and the shared host sweep awaits integrated qualification.
- Validate ordinary text-event owners using the existing published accessibility index with live-path fallback, avoiding wide-tree searches while preserving stale-owner refusal; directed resolution-count coverage compiles, runtime pending.
- Preserve the preceding HWND TSF association when a focus callback activates a successor while an outer document is still staged.
- Reuse Tree tooltip geometry on repeated unchanged hover and bypass measurement for explicit tooltip text, with host and geometry invalidation. Native regression and paired performance qualification remain pending.
- Revalidate Tree input after synchronous embedded invalidation and contain native mouse-leave callback failures while preserving replacement tooltips; focused test translation units compile, integrated runtime pending.
- Revalidate Tree input after invalidation, tooltip and animation wake callbacks before continuing against an owner that may have retired or rebound; embedded cancellation-retirement fixtures compile and integrated runtime remains pending.
- Preserve Tree scroll position on refresh, stabilize incremental typeahead, report initial keyboard selection, and route modified clicks and boundary wheel input correctly. Native qualification remains pending.
- Avoid badge text shaping during Tree expander hit testing while retaining shared lane geometry for right-to-left and reserved spacing. The new pointer regression and paired resource qualification remain to run on the integrated candidate.
- Bound Tree expansion animation preparation and reuse stable-ID indexes during painting; large trees apply expansion immediately. Native and performance qualification remain pending.
- Bound Tree item accessibility status bursts and pending item-property notifications, and use weak-identity event senders for Tree selection, expansion and status events. Embedded client and held-delivery regressions require execution on the integrated candidate; platform and performance qualification remain open.
- Resolve supplemental tooltip targets again after clearing visible content, so an embedded callback that replaces a document cannot publish its retired title; cover generic-to-rich transitions and nested source setters.
- Report nonzero tooling test exits and skipped duplicate changelog fragment names while continuing the remaining tests and preserving retry idempotence.
- Validate closed RichMarkdown YAML and TOML metadata without changing source, with distinct invalid, duplicate, unresolved-alias and capacity diagnostics; complete conformance and qualification remain in progress.
- Made text-store read-only insertion return the TSF-specific result consistently and corrected the historical application-store assertion to the same contract.
- Notify native text services when text layout or window position changes, transfer exported text buffers into snapshots, and avoid full-prefix scans at established ASCII grapheme boundaries. Native and performance qualification remain pending.
- Buffer TextField UTF-16 surrogate pairs until complete and cancel pending input on context changes, so callbacks and accessibility never observe a half character. Native qualification remains pending.
- Guard TextField mutations and Slider visual transitions when synchronous embedded invalidation retires their controls. Native qualification remains pending.
- Show an I-beam over enabled text-field and rich-editor content, including read-only content; text-field buttons retain their normal cursor. Focused cursor coverage is included; complete native qualification remains pending.
- Remove shadowed local names from the image-caption and mathematical ink test oracles to keep every native profile warning-free.
- Recover native shared graphics after device loss during swap-chain, back-buffer or target-bitmap creation, with injected WARP regression coverage. Native qualification remains pending.
- Make SVG stream dependencies self-contained for static-library consumers and include the diagnostic declaration directly in the shared SVG test fixture.
- Prepare bounded, DPI-aware SVG image bitmaps in tiles so ordinary drawing uses retained resources, including authored-size and device-recovery coverage.
- Render bounded one-line Mermaid state notes on their requested side with accessible descriptions.
- Render bounded Mermaid state fork and join pseudostates as direction-aware native bars.
- Render bounded nested Mermaid state composites with locally scoped terminal states.
- Render bounded Mermaid state choice pseudostates as native diamonds while preserving unsupported source.
- Corrected the read-only source snapshot adoption test to establish its scrolled state explicitly.
- Gate the experimental direct source-ink renderer behind an independent default-off preview switch while preserving canonical Markdown source coloring. Paired performance qualification remains pending.
- Test source ink against supported inline and display math delimiters and literal inline bracket escapes.
- Cover Separator catalog allocation failures and document the optional native initial-child batching policy.
- Prepare semantic text layouts from display text and runs without allocating artificial source identity maps, preserving ordinary projection validation and transactional staging.
- Render counted NUL as the replacement character while preserving exact RichText source and undoable edits.
- Exercise public file-drop and bounded SVG APIs in the extracted SDK smoke and compile FileDrop independently in the source-pin consumer.
- Add word-wise keyboard deletion to rich and source editing, preserving structural source mapping and source-session bounds; native qualification remains pending.
- Add bounded RichMarkdown wiki links and image embeds with application-owned target resolution, exact source mapping and linear lookahead; focused x64 Debug parser and embedded WARP checks passed, with integrated qualification pending.
- Reduced pending v0 rich navigation work while preserving full-projection source mapping.
- Added opt-in source-aware URL-on-selection paste for rich text editors.
- Preserve supplementary scalars and combining text elements when coalescing rich editor typing and source deletion undo groups.
- Unwrap unclosed Markdown fences while preserving representable quote and list containers.
- Coalesce adjacent direct word typing into bounded undo groups while retaining composition and explicit edit transactions; native qualification remains pending.
- Retire pending typing-policy context when Markdown profile or editor presentation changes.
- Select a rich-editor paragraph with a third consecutive click in native and embedded hosts, including through a scrolling panel. Focused embedded coverage is included; complete native qualification remains pending.
- End pending Markdown typing triggers on Escape and navigation commands.
- Show authored Rich text link and image titles through the host's delayed tooltip, with editable Ctrl gating and lifecycle cleanup.
- Preserve newer editor state when clearing an authored-title tooltip reenters a setter, and keep inline source help separate from authored titles.
- Add opt-in horizontal table overflow that preserves minimum word widths and reports the full retained content extent in either reading direction.
- Add source-exact Markdown table alignment and adjacent row/column moves, preserving directional selection and undo; native qualification remains in progress.
- Rich Markdown tables preserve each column's minimum word width before distributing remaining wrapping space, including right-to-left layout.
- Preserve an interior caret when paired typing materializes an empty Markdown table cell.
- Add opt-in bounded SVG image resources with caller-owned admission and device-generation preparation, retaining alternatives on unsupported targets.
- Reduced pending rich-text source navigation and erase work with Unicode-safe local source windows.
- Added RichTextEditor font zoom, explicit tab stops and opt-in monospace Source view, preserving source, selection, history and focus.
- Add optional source and code-block Tab indentation with atomic multiline undo and host focus escape; native qualification remains pending.
- Add bounded ordinal source search with case and whole-word options, suitable for existing highlights and atomic source replacement; native qualification remains pending.
- Add a guarded, one-undo transaction for moving an editor's selected source. OLE text-drag routing and full runtime qualification remain pending.
- Preserve read-only Source mirror scroll and reusable geometry across synchronization, clear stale link hover, and retain failed image results until explicit refresh or policy changes.
- Add opt-in source line numbers, whitespace guides and unwrapped horizontal scrolling, including source input geometry and intrinsic table overflow. Focused x64 Release native/embedded checks and WARP pixels cover the new behavior; complete six-profile, allocation and performance qualification remain open.
- Add an opt-in selected-source drag gesture with system thresholds and a guarded callback for application transport. Full OLE routing and runtime qualification remain pending.
- Coalesce bounded same-direction source deletion runs into one undo group; native qualification remains pending.
- Expose allocation-free logical source caret line and UTF-16 column queries, with mixed-line-ending and immutable-snapshot coverage; native qualification remains pending.
- Offer default-off smart punctuation replacements with atomic undo and code/composition safeguards.
- Share the bounded owner-turn work budget between Markdown parsing and semantic preparation.
- Expose semantic prose word enumeration, visible display bounds and word counts for consumer spelling and statistics integrations; focused x64 Debug embedded checks passed, with integrated qualification and performance measurement pending.
- Give Subtle Markdown table headers and inline code a theme-resolved surface, with retained bounded chip rectangles and independent raster coverage.
- Coalesce adjacent plain semantic deletion transactions while preserving separate structural markup cleanup undo.
- Prepared a union selection mask and reused viewport layer so multiline rich-text selections redraw selected text once per frame, with draw-work coverage.
- Publish the end of a rich editor selection gesture synchronously when the editor is hidden or disabled.
- Add wraparound next and previous source-match selection to the rich editor; native qualification remains pending.
- Connect revision-guarded search results and active-match state to rich source highlights; native qualification remains pending.
- Added prepared RichTextEditor scroll geometry, guarded scroll notifications and an optional RTL-aware vertical scrollbar; geometry queries and painting no longer reveal the caret or mutate scroll.
- Record the current shared-turn, image-completion and width-reflow implementation and distinguish optional consolidation from existing lifecycle contracts.
- Add source-exact top-level thematic-break insertion with line-ending preservation; nested container and native qualification remain pending.
- Share nonallocating thematic-break admission between the command planner and state query; remaining command applicability and native qualification are pending.
- Add source-exact replace-current-match with native composition and undo guards; native qualification remains pending.
- Add editor-level source replace-all as one composition-safe undo transaction; native qualification remains pending.
- Add an opt-in interactive read-only task policy for pointer, keyboard and UIA, with exact undo and stale-peer retirement; focused x64 Debug native/embedded checks passed, with integrated qualification pending.
- Quote whole tables, HTML, code, rules, and reference definitions with their source lines intact.
- Correct the thematic-break quote fixture for RichMarkdown metadata ownership and verify metadata refusal and other block-owner quoting; native qualification remains pending.
- Preserve selected parsed empty lines when applying source-exact quote commands; native qualification remains pending.
- Add a bounded source-exact quote toggle and indent/outdent command for supported text lines; native qualification and remaining nested-container behavior are pending.
- Wrap quote-contained Markdown paragraphs in fences while preserving their physical container prefixes.
- Unwrap closed Markdown code fences inside quote containers while retaining quote prefixes.
- Preserve quote container prefixes when exiting closed or unclosed fenced Markdown code blocks.
- Quote or unquote fenced Markdown code blocks as whole source structures.
- Outdent a complete quote through backward join at its first paragraph, preserving later lines and one-step undo; native qualification remains pending.
- Avoid native text-cache copies when checking code-exit command availability or structural composition ownership; native qualification remains pending.
- Stage rich selection, highlight and native composition rectangles during content preparation instead of constructing them during Paint; native qualification remains pending.
- Add explicit, fallible preparation of one exact Markdown command request for allocation-free availability queries during composition, and retain source and command state after preparation failures. Correct display-tag fixtures, preserve escaped dollar signs in equation labels, and use theme colors for diagrams on translucent surfaces. Native matrix and delivery qualification remain required.
- Expose prepared caret-word source ranges with Unicode grapheme boundaries, exact transformed owners and disjoint hidden-markup mapping; native and performance qualification remain pending.
- Cache mathematical text formats per preparation generation, honor configurable math font and host locale, stage large image uploads within a pixel-byte budget, and expose pending ink/guide stages accurately. Share layout-option compatibility without changing v0's semantic-only omissions; integrated native, failure, pixel and paired performance validation remains pending.
- Keep whole-reference layouts immutable during drawing, compare prepared text/style blocks without a redundant whole projection, and derive native diagram factories inside semantic geometry from the supplied raster target. Add independent-source reuse/style-change and derived-factory identity checks; final native and performance qualification remains required.
- Consolidate pending rich layout identity and accessibility editor access while preserving stale-owner and image-completion guards.
- Prevent middle-button auto-scroll from overlapping an active pointer gesture; primary takeover and capture cancellation preserve source and stop scrolling.
- Made malformed and over-budget rich file-paste preparation fail atomically without throwing content errors.
- Add opt-in Unicode first-strong direction per semantic paragraph and table cell, preserving host table order and image ownership; focused x64 Debug embedded WARP and Unicode generator checks passed, with native and integrated qualification pending.
- Cull offscreen rich geometry and decorations through cooperatively prepared, order-preserving paint indexes while retaining selection and resource-failure behavior.
- Preserve viewport-edge stroke pixels and prior paint indexes on allocation failure when rebuilding the shared culling index.
- Add explicit ordered-list renumbering with continuation indentation, overflow guards and atomic undo; focused x64 Debug planner and embedded editor checks passed, with integrated qualification pending.
- Route opt-in Unicode text MOVE gestures through the application-owned OLE adapter, with same-document token checks, one-undo movement, and a guarded external completion path. A focused no-activation COM transport probe passed; whole-source runtime qualification remains pending.
- Add note-aware structural editing, source diagnostic navigation, and a richer embedded example.
- Extend source-exact quote commands to representable list and nested-quote prefixes; native qualification remains pending.
- Preserve nested list and quote container prefixes when inserting representable Markdown hard breaks.
- Generate closed fenced-code triggers inside parser-proven empty quote and list containers.
- Allow source-exact language updates on fenced code blocks inside Markdown containers.
- Recognize direct Markdown marker triggers in parser-proven empty quote and list containers.
- Retain unchanged native-object source fallbacks across unrelated edits when their view and container geometry remain compatible.
- Retry rejected native formulas when surrounding heading or container styling changes.
- Batch native formula and diagram geometry refusals into one source-preserving semantic rebuild.
- Extend bounded native class diagrams with notes, namespaces and simple member generics, add chronological sequence diagrams and vertical math arrow delimiters, and share explicit image/math/diagram admission. Contain deterministic rich-preparation failures at the exact view key and preserve fallible geometry reuse construction; integrated platform, resource and paired performance qualification remains pending.
- Extend immutable RichText accessibility labels to native chart families, ER relationship vocabulary and display/fenced equation diagnostics, preserving authored text and the shared native-object admission bound.
- Support bounded multiline top-level display-math insertion without splitting its Markdown source envelope; native qualification remains pending.
- Allow mixed quote toggles to quote previously unquoted selected lines without deepening existing quotes; native qualification remains pending.
- Add middle-button rich-editor auto-scroll using host animation ticks, including embedded pointer and sample scheduling support. Focused embedded coverage is included; native and embedded runtime qualification remains pending.
- Guard consumer context-menu observer failure so a delivered request never triggers a second menu; native allocation-injection qualification remains pending.
- Admit the named math target's 16,384 source units, 4,096 syntax nodes, 64 nesting and row/column limits and 1,024 matrix cells; share 32,768 source-ordered records across native objects and measure matrix cells in one traversal.
- Keep recursive math-parser frames small by separating structured, style and terminal command handling; verify the 64-level target on the ordinary Debug thread stack without increasing its stack reservation.
- Add inline and display math source insertion commands with bounded delimiter-safe envelopes; native qualification remains pending.
- Correct native math operator glyphs, prime scripts and heading/caret geometry, and preserve literal backslashes in unquoted Mermaid labels. Shared native/embedded regressions require execution on the integrated candidate; full math/source-editing and resource qualification remain open.
- Share nonallocating math-insertion admission between the command planner and state query; other command applicability and native qualification remain pending.
- Offer default-off Markdown marker and fenced-code auto-format triggers with atomic undo.
- Report literal Markdown insertion availability from the same bounded source predicate used by its planner, including opaque inline and payload capacity checks.
- Report mixed list command state across interior and nested source intervals without heap allocation; native and performance qualification remain pending.
- Wrap representable list-contained paragraphs in fenced Markdown code while retaining list ownership.
- Preserve list markers when unwrapping nonempty fenced Markdown code blocks inside list containers.
- Preserve representable list continuation prefixes when exiting fenced Markdown code blocks.
- Added guarded RichTextEditor link activation through Ctrl+click, Ctrl+Enter and UIA, with caller-owned external navigation and exact-source local heading fragments.
- Share physical-line selection admission for paragraph and hard-break commands with state queries; remaining site predicates and native qualification remain pending.
- Keep source-guide and code-label allocation failures inside fallible preparation by transferring staged projections through the canonical layout seam.
- Report structural joins unavailable for noncollapsed selections, unsupported leaves and non-edge carets using the planner's shared admission checks; full container applicability and native qualification remain pending.
- Made RichTextEditor input allocation failures decline before commit and remain handled after publication, preserving pending surrogate pairs for retry and keeping observer failure policy explicit.
- Add RichMarkdown highlight, inserted, superscript and subscript delimiter extensions with exact source mapping and script fallback; focused parser/semantic checks passed, with integrated native and performance qualification pending.
- Distinguish Rich Markdown's optional single-tilde subscript from the unchanged CommonMark and GFM strikethrough expectations in the shared parser fixture.
- Bound malformed image presentation suffix fallback to its current leaf and line, preserve crossed inline owners, and reject DEL in captions; shared semantic regressions compile and integrated runtime qualification remains pending.
- Add inert Markdown image insertion with escaped metadata and shared document-relative file path conversion; native qualification remains pending.
- Allow applications to replace a completed rich image with bounded immutable frames while retaining source and publication guards.
- Cover repeated immutable image frames, unique decoded-byte accounting, allocation and raster failures, and the embedded host retry boundary; runtime qualification remains pending integration.
- Preserve surrounding Markdown style wrappers when inserting an image inside their source body; native qualification remains pending.
- Coalesce RichText image completions into one retryable owner-turn resource publication.
- Add guarded application-owned rich image activation intents without changing source, history or existing link navigation.
- Added bounded CF_HTML fragment transport and an opt-in application Markdown paste converter.
- Rendered inert HTML comments without their contents and added keyboard/inserted-text style aliases, preserving exact source offsets and whole-leaf fallback for unsupported HTML.
- Render supported quoted `align` values on balanced HTML paragraph and div blocks with physical left, center and right placement in either reading direction, preserving exact source and source-based caret geometry. Preserve eligible image requests when a soft-break presentation change rebuilds semantic identity.
- Use bounded snapshot rings for undo and redo, retaining atomic failure behavior and held revisions.
- Verify prepared undo/redo rings run without allocations while first-use redo-ring allocation failures preserve the complete source and history; native qualification remains pending.
- Normalized overlapping source highlights before geometry preparation and indexed visible rectangles, preventing repeated whole-document mapping and offscreen highlight draw work.
- Let the structural backward-join command remove a heading marker at the start of its visible text, retaining source and undo behavior; native qualification remains pending.
- Add semantic Shift+Enter hard-break insertion for supported paragraphs, quote prefixes and list items; native qualification and deeply nested container continuation remain pending.
- Extend semantic hard-break insertion to supported single-line selections; native qualification remains pending.
- Navigate reordered rich-text footnotes in visual order while preserving ownership of source caret sites.
- Add keyboard traversal and activation of generated RichText footnote backlinks.
- Add a source-exact RichMarkdown footnote insertion command with normalized identity collision checks and atomic undo; native qualification remains in progress.
- Allow guarded inline formatting, links, and task actions inside resolved RichText footnote bodies.
- Add opt-in find-request and next/previous source-search shortcuts; native qualification remains pending.
- Guard find-request observer lifetime and preserve the fatal observer-allocation policy across input failure handling; native qualification remains pending.
- Add application-owned RichText file-drop routing and context-aware multi-file paste, preserving prepared caret sites and source history; native ARM64 runtime and final performance qualification remain pending.
- Fixed file-reference paste at uniquely owned table cell ends while preserving padded-cell ambiguity checks.
- Make RichText appearance font overrides and the editor's empty default argument fallible under MSVC Debug allocation failure; a native constructor probe changes from termination to caught allocation failure, with persistent construction sweeps added. Correct the math-format fixture to compare DirectWrite's canonicalized locale case-insensitively; integrated profile validation remains pending.
- Add bounded inert semantic HTML and rendered-text export, explicit Unicode/CF_HTML copy, and clipped prepared-page drawing. Focused fake-clipboard, allocation-failure and supplied-device raster probes passed before heading-index integration; integrated native and print-device qualification remains pending.
- Verify the public rich-text export header independently in relocated consumers and exercise rendered heading and emphasis export in the extracted SDK smoke; keep semantic-extension assertions unconditional for the current library.
- Add single-line source-exact insertion of escaped literal Markdown text; native qualification remains pending.
- Retain an empty list item when unwrapping its empty Markdown code fence.
- Add Alt+Up/Down movement for paragraph lines, sibling list items and raw source lines, retaining selection and undo; focused x64 Debug planner and embedded editor checks passed, with integrated qualification pending.
- Add standard legacy clipboard chords and literal Ctrl+Shift+V paste to the rich editor; focused x64 Debug clipboard regression passed, with integrated qualification pending.
- Add opt-in heading, strikethrough, inline-code and link-edit shortcuts while preserving AltGr and zoom reset; native qualification remains pending.
- Let an explicit rich-editor table command convert bounded quoted TSV or CSV into an undoable Markdown table; focused x64 Debug planner and embedded editor probes passed, with integrated qualification pending.
- Add an optional localized rich editing context menu with lifetime-guarded asynchronous command dispatch; embedded HWND-less and native qualification remain pending.
- Add revision-guarded rich source background, underline, squiggle and foreground decorations with prepared geometry and theme roles; native and performance qualification remain pending.
- Reject oversized decoration replacements atomically and report reflow capacity separately without withholding the document frame; native qualification remains pending.
- Add optional source-backed UI Automation annotations to rich source decorations, with localized generic/highlight/spelling/grammar kinds, TextPattern2 annotation ranges and bounded prepared type coverage. Keep private overlays and unchanged source/selection/history intact; retire replaced exposed peers. Integrated delivery qualification remains required.
- Add independent opt-in caller-resolved data image requests, with bounded exact URI admission and cancellation isolated from remote and local image work.
- Admit counted RichText UIA search in Source, v0 and semantic views using the retained source capability rather than optional semantic geometry; cover embedded NUL needles, reverse and case-insensitive search while retaining ordinary-control Unicode validation.
- Kept counted NUL queries searchable across the complete rich-text source instead of treating them as malformed text.
- Preserve counted NUL in RichText source, UTF-8 codecs, text services, and accessibility while refusing nonrepresentable Unicode clipboard copies.
- Expose the localized rich default-menu model and action dispatch for HWND-less embedded hosts; native popup qualification remains pending.
- Preserve or place the rich editor selection appropriately before invoking a consumer context menu, with guarded callback reentry; native qualification remains pending.
- Report every structural command unavailable during an active native composition while retaining current presentation state; native qualification remains pending.
- Expose allocation-free current Markdown style, heading and list state with explicit unknown command applicability; native qualification and complete applicability queries remain pending.
- Share dialect-extension admission between structural command planning and state queries; remaining site predicates and native qualification remain pending.
- Updated the retained source-codec regression to verify complete counted-NUL round trips and undo while preserving strict Win32-string validation.
- Add bounded pluggable code token coloring, Subtle code frames, language badges, line numbers and a localized accessible copy-intent action. Focused x64 Release coverage passes; full platform, allocation and performance qualification remain open.
- Share nonallocating code-language admission between the command planner and state query; remaining command applicability and native qualification are pending.
- Add Ctrl+Enter source-exact exit from top-level fenced code, including closing an unclosed fence; nested container and native qualification remain pending.
- Share a nonallocating code-exit admission predicate between the editor query and structural planner; remaining command applicability and native qualification are pending.
- Add source-exact top-level fenced-code wrapping, unwrapping and language commands with collision-safe delimiters; nested containers and native qualification remain pending.
- Keep empty HTML clipboard strings fallibly constructed so Debug iterator-proxy allocation failures reach the existing HRESULT recovery boundary. Retain owned, atomic clipboard staging and the existing allocation-failure suites.
- Extend clear-formatting to single-style partial selections and inline code through the source-exact style splitter; native qualification remains pending.
- Extend clear-formatting to fully selected source links while preserving their text and undo behavior; native qualification remains pending.
- Add source-exact clearing of fully selected Markdown emphasis, strong and strike wrappers; partial ranges and native qualification remain pending.
- Clear complete Markdown autolinks to escaped literal text that does not relink when reparsed.
- Reconcile RichText capability descriptions, keep an exact validated capability table in the usage guide, and move earlier qualification prose to its source-bound measurement archive. Add negative documentation fixtures for status drift, omitted rows, invented capabilities, missing bounds and duplicate identities; full native, physical and performance acceptance retain their own evidence.
- Add opt-in RichMarkdown soft-break and paragraph Enter policies while retaining source, undo, and existing default behavior; native qualification remains in progress.
- Add opt-in, bounded DIB clipboard paste through application-owned asset storage, preserving one undo and stale-input guards; focused x64 Debug fake-clipboard and embedded WARP probes passed, with integrated qualification pending.
- Declare all supported build profiles for the standalone RichText preparation probe.
- Offer default-off paired delimiter typing with atomic undo and selection wrapping.
- Accept revision-guarded rich text annotations before layout and publish their eventual geometry admission through the existing status.
- Add immutable consumer overrides for generated RichText accessibility text with unchanged English defaults, owned bounded strings and reorderable footnote templates; source, authored metadata and undo history are preserved. Native and embedded lifecycle qualification is pending.
- Schedule embedded preparation when the rich editor accessibility-label dictionary changes, so newly localized semantic providers are published; native qualification remains pending.
- Avoid repeated full-prefix scans for reverse movement and backspace across ordinary Unicode text while retaining Unicode grapheme context.
- Guard control setters against synchronous embedded preparation callbacks that retire their control or replace its tree, and clarify the supported callback boundary. Native qualification remains pending.
- Exercise device removal during ResizeBuffers on an existing native WARP swap chain, including shared-generation retirement and a recovered resized frame; compile-only verification passed and integrated runtime remains pending.
- Generate and validate explicit release-note cuts while preserving previously published history.
- Expose exact source editing for hidden Markdown reference definitions by F2 or revision-checked syntax node; focused x64 Debug embedded source-session coverage passed, with integrated qualification pending.
- Bind inline parser diagnostics to the canonical configuration header and retain owned paired table text until its source transaction finishes.
- Run independent non-foreground test suites concurrently when explicitly requested.
- Preserve nested ScrollPanel hover when a child extraction is refused by a reentrant focus decision.
- Add an owner-thread native presentation visibility signal that suppresses painting and animation subscriptions while an application reports occlusion, then resumes with a full frame; retain the separate embedded visibility API and default behavior.
- Exercise math, diagrams and decoded images through the same native and embedded source, geometry, mode-switch and undo contract.
- Let native character input decline an allocation failure atomically instead of terminating inside MSVC Debug's noexcept empty-string constructor.
- Render standalone attribute-free HTML horizontal rules through native thematic-break geometry while retaining exact source, with an independent pixel oracle.
- Render bounded attribute-free HTML mark ranges with retained theme surfaces, high-contrast outlines and exact nested source/style ownership.
- Route bounded native HTML images through the shared image alternative, resource request and completion pipeline, preserving source and remote opt-in behavior.
- Wait for bounded native content preparation before checking the recovered WARP frame after device loss.
- Clarify native Attach idempotence and incompatibility rules for presentation, initial batching and explicit WARP options; existing attachment tests remain the behavior oracle.
- Render bounded multiline Mermaid state notes with exact source fallback.
- Bound hosted MSVC bootstrapper download and installer waits, retain failure logs, and terminate only the timed-out owned installer tree.
- Run every pinned Mermaid fence through the bounded parser and preserve independent semantic expectations, source identity and fallback diagnostics.
- Preserve keyboard-focused submenu state when a stationary ancestor pointer message arrives; foreground qualification remains pending.
- Make default-menu and host empty-container construction fallible in MSVC Debug and add a model allocation-failure sweep; native qualification remains pending.
- Scale explicit point-based math rules with editor zoom and retire stale prepared math on scale changes.
- Support bounded math text weight, upright and normal style resets.
- Verify normalized mathematical text across nested text-mode groups while preserving exact whitespace and symbol assertions.
- Shape mathematical text-sans and text-monospace using the configured body and code font families.
- Add bounded TeX text accents for ordinary and colored mathematical text.
- Give named native math failures typed diagnostics and add ordered AST expectations for the 20 pinned target formulas; source-preserving fallback text is unchanged. Native qualification remains pending.
- Add bounded display equation tags with separately prepared centered body and trailing label, preserving authored source and retaining both shaped layouts across width changes.
- Expand bounded native math notation with hash-pinned Unicode symbols and TeX atom classes.
- Render bounded centered substack rows inside native mathematical notation.
- The bounded math profile supports display-style darray cells and single-column left or centered script-style subarrays. Existing array bounds, source refusal and staged geometry rules apply.
- Add aligned starred matrix forms and retain the 64-level parser stack bound.
- Render bounded over- and under-annotations on native math expressions while retaining their spacing classes.
- Keep the over-capacity mathematics fallback fixture aligned with the public source-unit limit.
- Add scoped native mathematical size declarations with bounded prepared text sizes and pinned script-size mapping.
- Mathscr uses a distinct verified system script face for uppercase Latin letters. Missing face or glyph coverage retains the exact formula source, and a later preparation generation may retry. The native face is an approximation of KaTeX script metrics.
- Render bounded explicit mathematical fraction rules in pt, em and ex units.
- Support independently positioned display-math row tags with bounded preparation, source-preserving refusal and width-only reuse.
- Matrix and substack double-backslash row separators accept bounded nonnegative point, em and ex spacing. Preparation places each following row using the authored spacing, with point values following the editor zoom; invalid dimensions retain the complete formula source.
- Reuse generation-owned math font constants and finalized formula geometry across width-only rich text reflow; changed resource or font identity rebuilds them. Native and performance qualification remain pending.
- Native math parsing and prepared geometry use smaller recursive frames for admitted deep expressions, including nested matrices and fractions. The ordinary-stack corpus covers both parsing and geometry at the existing depth boundary.
- Initialize the math raster fixture through the shared WIC factory so isolated and full runs establish the required COM apartment.
- Render short mathematical matrix rows with bounded implicit empty cells.
- Add bounded poor-man-bold overprinting to native mathematical text.
- Reduce bounded math parser recursion frames and reject unsupported explicit row spacing without misrendering it.
- The bounded mathematical parser consumes nonumber and notag without adding geometry; the profile does not synthesize automatic equation numbers. Explicit tags retain their separate behavior.
- Render escaped mathematical norm bars as double vertical bars in ordinary, sized, and scalable forms.
- Text family, weight and shape groups may be nested in mathematical text. Parsing reuses the bounded text-body policy, preserves the existing ordinary-text dollar and whitespace behavior, and stages combined DirectWrite properties.
- Render supported negated mathematical relations as their Unicode relation glyphs.
- Overline and underline segment accents stage a bounded line with both end bars, matching the pinned KaTeX segment shape.
- Share a bounded leaf-local terminator index across math openers and clear it on replacement or cancellation.
- Preserve the pinned math spacing class for `\ldots` while leaving a literal ellipsis ordinary; the shared math corpus checks the resulting geometry.
- Apply bounded OpenType mathematical script kerning to verified single-glyph operands with exact source and safe fallback for unsupported font data.
- For a single italic glyph, accent positioning uses the shaped glyph center and a bounded half italic correction instead of counting the font overhang twice. Compound bases retain their existing centered placement.
- Keep inline code and HTML tokens from being consumed by an earlier unmatched math delimiter.
- Preserve angle-autolink ownership when an earlier unmatched math opener scans for a closer.
- Render bounded infix fractions and fenced binomial forms while preserving source on ambiguous operators.
- Admit the five previously missing Greek symbols in the bounded native math target and verify their Unicode identities. Native qualification remains pending.
- Use staged glyph ink for mathematical script and fraction spacing, with conservative bounds for compound operands and shared measured and painted shifts.
- Add bounded general fractions with independent fences, zero/default rules and style selection.
- Accept bounded unbraced general-fraction delimiters and braced above dimensions.
- Use bounded OpenType math italic corrections and scalable delimiter variants with deterministic fallback.
- Add bounded scoped legacy math font switches with explicit nested override handling.
- Preserve retryable DirectWrite font and glyph failures during native math preparation.
- Assemble bounded OpenType MATH delimiter parts for tall native formulas.
- Prepare deeply nested mathematical layouts with a bounded explicit traversal stack, retaining source order and formatting while avoiding recursive flattening overflow.
- Dot and double-dot accents stage filled circles, retaining their bounds and selected or author-color paint behavior.
- Avoid repeated failed math-opener scans using the shared eligible-closer index while preserving opaque capacity fallback.
- Render parenthesis aliases, relation-shaped fences, and slash delimiters in native math.
- The bounded native mathematical profile stages directed hook arrows and single or paired harpoons with independent upper and optional lower labels.
- Render bounded extensible math arrows and equality with optional lower labels.
- Allow bounded mathematical alphabet expansion to produce surrogate-pair text without rejecting an otherwise admissible source.
- Render bounded unnumbered align, gather, split, and equation environments inside mathematical notation.
- Support scoped emphasis in mathematical text, including colored text.
- The bounded native mathematical profile stages double-headed left/right arrows and opposing arrows, including upper and optional lower labels.
- Apply bounded OpenType MATH device corrections at the actual host DPI and invalidate geometry when DPI changes.
- Accept the bounded TeX cr row separator in native math matrices and substacks.
- Retain staged ink unions for mathematical rows and nested fractions and scripts so compound operands use accurate gap constraints.
- Exercise every pinned KaTeX support-table row through native math admission and bounded preparation, with explicit provenance for samples and command-only probes.
- Add scoped native math color, text color, colorbox and framed colorbox presentation with source-preserving refusal, incremental target-bound shared brushes, and contrast-aware theme fallback.
- Size native math from its enclosing code or heading run and keep formula-edge carets aligned across DPI changes.
- Add display-style continued fractions with numerator strut geometry.
- Support right-braced and display-style native math cases within the existing matrix bounds.
- Align inline math edge carets to the enclosing text baseline, including isolated formulas, while retaining wrapped-line affinity.
- Prepare native over/underbrace and over/undergroup outlines with above/below annotations.
- Support scoped bold-symbol and normal-math styles in native notation.
- Render bounded native binomial notation with explicit display and text styles.
- The bounded mathematical profile stages over/under arrow accents and over-harpoons. Parser and preparation dispatch isolate unary work to preserve the ordinary-thread stack at the admitted nesting boundary.
- Add bounded native math arrays with source-preserving column alignment and refusal of unsupported rules.
- Prepare bounded vertical column rules in native math arrays.
- Prepare bounded native math array horizontal rules at row boundaries.
- Stage bounded dashed rules in native math arrays.
- Add bounded boxed, cancel, backward cancel, crossed cancel, horizontal strike, phasor and actuarial annotations to native mathematical previews, preparing their strokes while authored source remains unchanged.
- Bound repeated math opaque-token lookahead by reusing angle and HTML terminator searches.
- The bounded math profile accepts alignedat with the same explicit pair count and no-gap cell positioning as alignat.
- Add bounded alignat environments with explicitly paired, gap-free columns.
- Add bounded native check, breve, acute, grave, ring and under-accent geometry.
- Restore native triangular hat fallback and retain prepared ink bounds for small math accents.
- Fixed cooperative Markdown autolink preparation, original delimiter-run matching, combined native-object admission and exact source ink for bare links and escaped math delimiters.
- Reuse proven unchanged Markdown root subtrees during tracked edits, retaining full-parse fallback for ambiguous closures and rebuilding source-correlated results before publication.
- Reasserting an already adopted immutable Markdown snapshot now cancels superseded work without rescanning unchanged source. Native and performance qualification remain pending.
- Raise bounded TreeItem Name property notifications for same-identity legacy row renames, coalescing with status budgets and promoting large bursts to children invalidation; native and embedded directed coverage compiles, runtime pending.
- Keep layout style validation coverage using an actually unsupported style bit.
- Refresh label mnemonic underlines on changes and prepare mnemonic and typography layouts before paint.
- Retry a transient intrinsic-layout allocation failure once while retaining the last geometry and stopping after a repeated failure.
- Keep display-math, source-title hover and stale-drag fixtures aligned with their own-line, source-character and captured-press contracts, and fix canonical clipboard/test ownership warnings without suppressing diagnostics.
- Preserve embedded assertion diagnostics after injected iostream failures and expose the existing input allocation sweep as a focused diagnostic mode.
- Add exact inline math source editing through F2 and UI Automation while preserving surrounding Markdown formatting and normal source history; native qualification remains pending.
- Add exact inline source editing for Markdown links and images while preserving link navigation and neighboring formatting; guard empty inline source during reference scanning. Focused x64 Debug native UIA and embedded WARP fixtures passed; integrated qualification remains pending.
- Preserve unsupported Mermaid inline edge markup as source with a diagnostic.
- Add bounded authored image sizing, standalone alignment and explicit captions while retaining source ownership and staged image geometry.
- Admit standalone image presentation attributes split across contiguous inline nodes, preserving literal caption punctuation and refusing malformed or cross-boundary suffixes.
- Retain unchanged in-flight and staged image results across accessibility-label changes until rebuilt semantics rebinds them.
- Retain prepared IconOnly layouts while the effective format identity remains current, and reprepare after format-cache eviction. The WARP regression and paired resource qualification require execution on the integrated candidate.
- Render compatible horizontal OpenType MATH accent variants and bounded assemblies with vector fallback.
- Use the Grid viewport for page navigation, skip model walks for unhandled keys, and retire stale column state when IDs change. Native qualification remains pending.
- Preserve forwarded drag ownership through slider release and retain replacement capture chosen by a release callback.
- Verify reused changelog fold branches and allow withdrawal of pending notes while preserving exact generated changelog checks.
- Render bounded Mermaid subroutine nodes with inset rules.
- Render bounded nested Mermaid flowchart subgraphs and expose group membership to accessibility.
- Reuse exterior graph lanes for disjoint unlabeled edge intervals.
- Honor bounded Mermaid minimum link lengths in graph ranks.
- Size each Mermaid graph routing lane for its own label instead of the widest label.
- Wrap long Mermaid labels within bounded native text geometry.
- Preserve ordinary hash, comparison, and icon-like text in Mermaid labels.
- Render bounded plain inline Mermaid edge text with solid, dotted, and thick links.
- Render bounded Mermaid hexagon nodes with shape-aware layout.
- Initialize the COM apartment for the shared flowchart line-style raster fixture.
- Record independent exact issue codes, UTF-16 diagnostic ranges and reasons for all 105 original Mermaid flowchart examples; native corpus verification remains pending.
- Render bounded Mermaid label entities and explicit line breaks.
- Render bounded dotted, thick and invisible Mermaid flowchart edges with their layout and source semantics intact.
- Route unambiguous adjacent Mermaid graph nodes directly.
- Reconcile file-drop, bounded SVG, math tags, and retained editor documentation with their implemented paths while retaining qualification gates.
- Bind rendered export directly to the current semantic roles and document partial list-prefix selection behavior; export requires the exact matching SDK headers and library.
- Preserve partial generated list-marker selections once in whitespace-preserving HTML export; shared unordered and ordered marker range coverage accompanies the change and integrated host qualification remains pending.
- Preserve the original test-runner failure when evidence finalization also fails, report the secondary failure separately and continue to fail when finalization is the only error.
- Contain allocation failure at embedded input boundaries, conservatively consume callbacks that may already have committed, and suppress stale translated characters; directed pre/post callback tests compile, integrated runtime remains pending.
- Preserve deterministic embedded content-preparation failure HRESULTs separately from superseded-frame E_ABORT and leave retry under the owner bounded policy. Native qualification remains pending.
- Expose bounded Mermaid accessibility titles and descriptions through diagram UI Automation semantics.
- Reconcile the listed delivery plans with the current candidate and document application-owned shortcode insertion without changing historical evidence or qualification gates.
- Establish the required visible-host state before testing counted-NUL TSF reads, writes and undo; hidden hosts correctly keep native text services inactive.
- Preserve embedded NUL in stored source-search queries and verify shortcut navigation and atomic replacements against exact counted UTF-16 source.
- Record the relocated consumer's observed native-module probe totals and completed negative checks, rejecting missing or inconsistent evidence.
- Preserve prepared rich-text command state across an unchanged text-service composition while keeping changed imports invalidating it.
- Stop editable ComboBox submission continuation when its callback transfers the control to another host.
- Stop stale ComboBox popup and selection continuations when application callbacks transfer the control to another host.
- Preserve counted NUL and normalized line endings in code-copy callbacks while continuing to render NUL as a replacement character.
- Render bounded Mermaid class realization relationships with dotted lines and hollow triangle endpoints.
- Describe class realization as implementation in the accessible graph alternative.
- Render bounded Mermaid class dotted associations.
- Render bounded Mermaid class composition and aggregation with accurate diamond endpoints and accessibility.
- Draw bounded Mermaid class member compartments using measured text layout.
- Render bounded Mermaid class relationship cardinalities and expose them to accessibility.
- Render bounded Mermaid class member blocks and preserve unsupported or incomplete source exactly.
- Render bounded Mermaid class annotations above their class names.
- Preserve newer slider capture and drag gestures across reentrant preview callbacks, and contain throwing scroll observers after committing their offsets.
- Prepare Button shortcut widths outside painting and avoid repeated whole-tree walks during icon preparation. The retained visual and reentrancy regressions require integrated native execution and paired performance evidence.
- Prepare hyperlink-button underline width before paint so repeated hover frames do not create DirectWrite measuring layouts.
- Bound Grid and Tree bulk selection work by staging visible-order IDs and radix-sorting the membership copy, preserving selection on allocation failure. The large reverse-order regression requires execution on the integrated candidate and paired performance qualification remains open.
- Validate complete native build logs and test-source receipts before reusing artifacts, and bind CI ownership to its reviewed inputs.
- Allowed guarded native build retries after MSBuild creates a shortened tracking directory, binding its exact evaluated path and refusing populated or misplaced failure markers.
- Restore the document location before checking relative bitmap paste in the embedded text-service fixture.
- Correct first-strong paragraph direction for unassigned Unicode 17 scalars and explicit noncharacter/default-ignorable exceptions using the pinned DerivedBidiClass data. A focused pure bidi probe passed; complete native host qualification remains pending.
- Record the 31 October WIP-folder quality review in
  `Specs/Plans/WIP/WipFolderQuality_2026-10-31.md`, including the citation check
  of the delivery plans, the 28 October P1 anchors, and the rich-text audit line
  numbers against `fa5821c8`. Review only; no library, test or tooling behavior
  changes.
- Record the 31 October 15-day delivery red-team in
  `Specs/Plans/WIP/CodeReview_2026-10-31.md`. Independent confirmation of the open
  P1s, the DeliveryReview under-scope, consumer lock gaps and the sequenced Wave
  0-7 work. Review only; no library, test or tooling behavior changes.
- Adopt shared CI v1.0.7 with separate sandbox and workspace evidence uploads. Preserve paired native regression, production and archive validation; no product publication is performed.
- Remove hosted SDK and gallery publication workflows; keep native SDK ZIP/extracted-consumer qualification and local documentation generation. Shared CI refuses SDK publication routes. No public API, renderer or gallery pixels change. Correct compiler-free dependency validation to check the already independent tool and ports revisions without changing either pin.
- Refresh the production review of the ten-day merge window through #137 at `09f6d96a`. Every earlier P1 still
  reproduces. Second reviewers confirmed, corrected or refuted each earlier unverified item. The refresh adds a
  `Grid::SetModel` dangling model pointer after allocation failure, typed menu characters that cancel pending
  pointer cascade timers, tree-walk, hit-test and syntax-adoption costs, gaps in the zero-warning gate and the
  changelog fold, simplification proposals and seven new developer questions. Review only; no library, test or
  tooling behavior changes.
- Pin the common CI engine to v1.0.5: verify native portable winget registration, every installed command alias, declared smoke probes and owned cleanup; retain the compiler-free custom dependency status observer and recorded owner-only emergency PR merge route. Publication remains an explicit action requiring both matching native Release regression and production ZIP receipts.
- Document the explicit organization-owner, PR-only emergency merge route with a recorded reason and exact-head match; preserve actual checks and native publication qualification.
- Include the reviewed native build policy in the portable SDK, qualify the extracted consumer with zero warnings, and prove consumer-owned warnings still fail validation.
- Retain stdout/stderr and real exit codes for windowless hosted native commands through the common pinned CI engine v1.0.4.
- Upgrade the shared CI engine to v1.0.3, fixing manual formatter staging and distinct artifact/publication outputs. Preserve failed pilot receipts and require fresh native qualification for the new engine identity.
- Introduce the pinned organization CI adapter: compiler-free PR feedback, quiet-window main admission, native Release test-to-production gates, ZIP qualification and explicit publication. Preserve canonical project test, dependency, toolchain and evidence contracts; hosted rollout acceptance remains in progress.
- Fold changelog fragments on `main` after merge in DxUi, as in RedSalamander, RedXe, RedPrism, RedTilde and RedMonitor. A change keeps its fragment and never edits `CHANGELOG.md`, so parallel pull requests no longer conflict on it. PrePush (`Test-Changes.ps1 -Mode PrePush`, against `-BaseRef` or `origin/main`) and the CI `validation` job (`HEAD^1` for a pull request, the replaced tip for a push) run `Tools/Test-Changelog.ps1 -Base` and refuse any `CHANGELOG.md` change that is not an exact fold of fragments the base already holds. `Tools/Submit-ChangelogFold.ps1` folds `main` in a temporary worktree and opens the fold pull request without touching the caller's checkout; Git ignores the fold's lease and staged files, and the reviewed CI contract digest in `Tests/test-scopes.json` is refreshed for the edited workflow. Validation: the shared behavior suite passes through `Tools/tests/Test-Docs.ps1`, including the PrePush-runner case, and `validate.ps1` passes its five validators and every tooling test script. Native builds, hosted CI and an actual fold pull request were not run.
- Publish the final PR134 paired comparison with complete metric/control projections, role-bound retained binaries and independent replay. Preserve five raw flags, zero Holm regressions and no exact-budget rises alongside 71/72 unstable controls and the unqualified-policy CI refusal; consumer adoption and hosted RedTilde ARM64 stay open.
- Publish reviewed clean-Prepare qualification and precision evidence: all six hosted native profiles, 126 declared Full outcomes, two separate ASan detections and eight consumer modes pass. Preserve all 64 summaries from the separate eight-process batch diagnostic and its measurement limits; keep paired-policy, consumer and physical-platform acceptance open.
- Qualify the clean Prepare diagnostic correction with six isolated builds, all three x64 Embedded/oracle profiles, a new sanitizer detection probe and affected tooling checks; preserve prior products and reports. Native ARM64, foreground and paired performance gates remain separate.
- Require exact S_FALSE throughout clean Prepare diagnostic batches and warmups, with sticky negative oracle coverage and unchanged no-work/state guards. Library behavior, benchmark policy and historical evidence conclusions remain unchanged.
- DxUi F source `dbb6f1bea84db775c95cc392b4d7214253ecfb30` completed the six-profile build matrix, final static validation, 57 zero-skip ordinary x64 suite runs, actual ASan detection, and twelve local foreground runs with restoration unchanged; hosted PR #131 passed all six native profiles and other validation jobs. Its paired benchmark verdict is inconclusive (78 rows within noise, 72/72 same-side controls unstable), so the paired job and overall CI gate failed and performance acceptance is not claimed. Historical failures and unassigned causes remain source-bound; consumer and platform gates remain separate.
- Consumer progress updates now retry only recognized Windows replacement failures while the owned target and pending bytes keep the same file IDs, lengths and SHA-256 values; the three-call, two-wait, 250 ms retry-admission limit is checked after verification, and unknown/persistent/changed-state failures remain fatal. The readiness fixtures retain child diagnostics and include deadline red/green coverage. The current recovery candidate remains unqualified: its prior 9d static attempt failed validation, and current local, foreground and hosted gates remain pending.
- Keep the stationary root-switch fixture on active A until its popup is dispatch-ready, then establish the physical B position before the existing single-switch and keyboard assertions. Preserve the original bounds and six-profile hosted failure evidence; qualify the corrected fixture and consumer-journal readiness changes independently.
- Reconcile the qualification packet to current producer 0a2279c, retain the exact PR124 observer payload in superseded PR #129 recovery and verified private archival copy; exclude it from this selective handoff, and link the compact public observer summary. Refresh the scoped CI contract digest only for the reviewed ConsumerQualification test-fixture readiness and negative-control changes; preserve the existing profile coverage and all open qualification gates.
  The PR124 report set contains three distinct actual fixtures, so no single fixture label is assigned to the aggregate observer analysis. The current 0a source has six local builds and 57/57 ordinary x64 executions (including actual ASan runtime) passing; the twelve-suite foreground matrix is NOT RUN. Hosted run 40777143980 has three failed x64 native jobs and failed ARM64 ASan, with ARM64 Debug/Release pending in the latest captured snapshot. Validation and remaining static findings are recorded in the packet and WIP owner plan.
- Control keyboard root-switch fixtures with held foreground, modal readiness and matching physical pointer state. Preserve the original assertions and deadlines, add cancellation/input diagnostics, and retain the earlier ARM64 failure causes as unassigned. Production Menu behavior and performance policy are unchanged.
- Cancel pending pointer cascade timers across the menu chain when keyboard navigation takes over, preserving AltGr. An ordered regression fails against the unchanged implementation and covers stale open/close timer delivery; final native qualification remains pending. Preserve the separate unassigned ARM64 info-row failure and retain its assertions while restoring the fixture's existing input safeguards.
- Add an ordered menu regression for keyboard takeover while pointer open/close timers are pending, including stale timer delivery against keyboard-focused children. Preserve the foreground failure at source d4a36c; the controlled red and production correction remain pending.
- Start the existing submenu delay when a popup appears beneath a stationary pointer over an enabled submenu row. Preserve keyboard selection, disabled/leaf rows, existing child ownership and timer behavior. Add a parked-pointer regression that fails against the unchanged implementation; final native and performance qualification remain pending.
- Add a foreground-gated Menu regression for stationary-pointer initialization of delayed submenu hover, plus disabled-submenu and leaf-row timer negatives. The original ASan failure remains retained; no build or runtime qualification has run for this test-only change, and the production patch is pending review.
- Separate profiling fixture parent setup from observed pipe-drain time. Retain the 0.2-second drain budget and three-second drain observation bound, require the exact inherited-pipe holder to remain alive at return and acknowledge release, and preserve identity-checked bounded cleanup. Controlled startup and EOF-wait negatives expose the earlier fixture boundary; complete final-source qualification separately from performance acceptance.
- Wait for modal posted-dispatch readiness before probing acrylic-metric popup geometry within the existing setup budget, preserve probe diagnostics and visual thresholds, and refresh the reviewed runner/CI contract after the qualification changes.
- Publish consumer progress as coherent atomic snapshots for concurrent readers, preserve collision and helper-failure diagnostics, and clear stale expected native probe status only after successful suite and evidence completion. Performance, consumer and hosted-platform holds remain separate.
- Guard the delayed submenu-close test's complete two-popup sequence with fresh, bounded foreground attempts and reacquire the owner before its tested popup. Preserve all hover/timer assertions and deadlines, retain interrupted traces, and add a controlled-loss regression; native validation remains pending.
- Preserve the requested reading direction when configured Icon, IconLarge and HeroIcon formats fall back to Small; add deterministic shared-factory cache coverage for all three roles. The focused regression has not yet been built or run; six-profile qualification remains pending.
- Record passing local x64 runtime qualification and ARM64 cross-builds for the common build policy, with immutable Release size evidence and remaining performance/CI gates explicit.
- Record the current native profile and pinned-archive policy audit, qualified native builds and explicit remaining runtime, performance and integration gates.
- Reconcile the toolchain contract with 16-character DxUi source/output locators, complete identity metadata and the retained conservative long-path compatibility guarantee.
- Bind scoped PR coverage to the repaired relocated-consumer runner's actual execution bytes through the canonical workflow digest, retaining the stale-digest rejection and requiring fresh scoped/full validation rather than treating an identity refresh as qualification.
- Compile the relocated public sample with its copied ComplexUi scene directory in the external project's include search, preserving public dependency includes and isolation from private library source paths. Retain the hosted missing-include failures and require the actual consumer build/render/conformance matrix.
- Resolve both shared benchmark headers through paths relative to the staged fixture. The historical baseline preprocessing control now supplies no private sample/support include directories and independently reproduces both missing includes before accepting and restoring the staged fix.
- Resolve the staged benchmark's shared scene relative to its header so historical baseline projects do not need a new sample include directory. A real MSVC preprocessing control reproduces the old missing include, verifies the staged fix, preserves baseline library inputs and restores the original harness.
- Settle owner activation and preceding mouse messages before each sent-cancellation menu case, verify foreground/focus again, and retain terminal owner diagnostics on failure. All four cancellation messages and dismissal/command assertions remain mandatory.
- Stage and fingerprint the build driver's console dependency in paired benchmark trees, fixing baseline startup before measurements. Regression controls reproduce the missing import, execute the staged module, reject warnings, preserve the baseline library/project and restore the original driver.
- Validate literal POSIX-path fallback in Linux console-tooling tests while retaining Windows URI escaping and OSC8 checks, with diagnostic, color, quoting and failure controls on both hosts.
- Prepare and verify the modal timer regression's visible foreground owner before starting its timers, and require observed popup entry before dispatch assertions. Timer-ID collision checks, fallback bounds and command/dismissal assertions remain unchanged.
- Validate canonical private include roots without lending test headers to shipping sources or private headers to the public API; bind the qualification fixture child to the current PowerShell engine and retain its output without changing readiness or termination deadlines.
- Preserve reviewed volatile behavior and scope the MSVC ARM64 Release LTCG model notice exception; validate its architecture/configuration boundary and unify successful build duration reporting.
- Fix owned signed/unsigned and drawing conversions, callback and test diagnostics; preserve identity/aggregate traits with narrowly reviewed declaration annotations. Classify dependency headers through evaluated MSBuild paths. Zero-warning native qualification remains tracked in the active build-policy plan.
- Unify native builds on /Wall without /WX and require zero diagnostics before accepting success; align Debug /ZI and ASan /Zi, enable Release-only /OPT:ICF, print green artifact/log links with quoted launch commands, and shorten consumer DxUi source/output folders while preserving complete collision-checked identities. Native qualification remains tracked in the active build-policy plan.
- Plan the production review of the 18-28 October merges (#87-#121) in
  `Specs/Plans/WIP/CodeReview_2026-10-28.md`: verified findings by priority, incomplete claimed fixes, still-open
  audit and review items, simplification proposals and developer questions. Review only; no library, test or tooling
  behavior changed, and nothing was built or run.
- Archive compact source-bound control diagnostics and qualification for the v3 profiling extension: all six local and hosted native profiles and 57 normal x64 suite executions pass, with actual ASan detection. Independently replay all 34 diagnostic processes; retain blocking-readback and slower CallingThread observations without changing canonical inputs, historical findings or the open performance-policy gate.
- Add a separate v3 complex-UI boundary diagnostic for explicit default, multiline and distinct-grid clean/dirty scenes, retaining frame-aligned QPC edges and surrounding owner CPU-query brackets with strict schema/runner controls. Canonical benchmark inputs, performance bands and policy remain unchanged; native qualification and causal interpretation remain open.
- Record exact SDK086 qualification across six hosted native profiles and external consumers, plus all twelve local keyboard/menu suite runs with zero skips and verified restoration. Preserve the actual sanitizer detections, ICF type-safety evidence and exact-pin RedTilde results while keeping performance policy, consumer platform and release holds explicit.
- Compare the deliberately rejected payload owner before destruction in the ICF regression's negative-control cleanup. Preserve the initial Release pass with actual folded deleters; qualify the final test revision separately.
- Keep private posted-payload type identity in writable per-type storage so identical-code folding cannot make distinct deleter addresses authorize a wrong Take or Reclaim; retain the deleter only for destruction and preserve single-module ownership scope. The focused WindowHost regression proves Release ControlTests folds the deleters, rejects wrong types, preserves correct ownership, and destroys taken, reclaimed, and drained payloads once; build and runtime qualification remain pending.
- Archive the final Markdown/caption qualification: all six standalone and consumer build profiles pass, with nineteen SDK suites and 67 consumer cases plus 32 captures in each x64 configuration and real sanitizer detection. Preserve earlier failures and source identities; native ARM64, physical input and paired performance remain open, and the original CI/performance queue stays paused.
- Record final x64 ASan 19-suite coverage and Debug/ASan build evidence for Markdown/caption changes; retain the earlier timing failure and remaining configuration, native-platform and performance holds.
- Add explicit hidden diagnostic capture that stages the current native frame before presentation, with first-frame caption hover and repeated-readback regression checks at three DPIs.
- Keep Markdown decoration and table staging opt-in and recover atomically from injected allocation failures, including MSVC Debug iterator-proxy construction and multiple tables. Shade quotes distinctly when theme surfaces coincide; add allocation sweeps and an independent background-pixel check. Final matrix and consumer qualification remain in WIP.
- Add opt-in subtle Markdown presentation for heading separators, content-sized tables, centered display math/diagrams and shaded quotes, plus caption button styles and native nonclient hover routing. Source editing remains unchanged; rendering and exact consumer adoption qualification remain tracked in WIP.
- Preserve an independently focused TSF document when restoring a non-null previous window association leaves thread-manager focus empty. Keep third-document, newer-transition and API-failure guards; add twelve deterministic Foundation ownership controls, including 64 replacement/retirement cycles. The separate hosted NativeTextInput failure remains unattributed; final-source native qualification is recorded separately.
- Keep non-text logical focus on hidden or zero-size native hosts without transferring keyboard focus or activating their HWND. Preserve visible native-transfer and logical-only behavior, callback guards and same-target handling; add ten owned-window observations with real client geometry and fail unexpected native transfers before foreground unavailability can skip them. Original failures and final-source qualification remain distinct.
- Archive the source-bound PR #119 compiler repair evidence: six native profiles, eight complete consumers, local Menu checks and exact paired replay. Preserve the unqualified-base policy, unstable-control and dual-judge holds, ARM focus limits, original failed attempts and the separate main NativeTextInput failure; no consumer repin or performance acceptance.
- Bound the independent Windows tooling job at 20 minutes after its observed 14m29s setup/validation run plus the new approximately two-minute installed-MSBuild project-profile regression. Keep all setup, tooling and ASan checks, other job windows and performance bands unchanged; mutation coverage rejects missing checks and unreviewed ceilings.
- Stage every canonically attested library and benchmark project before fresh paired builds, preserving original bytes/timestamps and strict complete-profile equality. Installed-MSBuild counterfactual coverage reproduces the omitted library's timestamp-dependent profile, verifies complete staging, and rejects changed compiler semantics; native Menu and hosted paired qualification remain separate pending gates.
- Retain separate Menu readiness predicates and bounded UI/driver/cleanup traces when a probe fails; submenu-retention failures also record owner foreground and cancellation-context flags. Existing native Menu assertions, timeouts, foreground rules and product behavior are unchanged. The prior hosted ARM64 Debug/Release failures remain unattributed pending exact-source validation.
- Keep every consumer conformance check while giving only cold ARM64 Release consumer qualification 20 minutes and its enclosing CI job 155 minutes; retain per-case timing and explicitly incomplete progress after a timeout. Native watchdogs and statistical performance bands remain unchanged.
- Wait for the hosted Visual Studio GUI bootstrapper and use its own exit code before verifying MSVC 14.52; retain installer diagnostics and cover delayed completion, paths with spaces, failure and no-install controls with a fake GUI installer. Actual hosted provisioning and native qualification remain separate gates.
- Integrate the sealed renderer qualification archive with current main while preserving incoming compiler, Grid and ProgressBar work. Keep the six native profiles tied to their original SDK702 source and retain separate consumer, performance-policy and platform holds.
- Archive the merged source-ink and Menu fixture qualification: six native x64/ARM64 profiles, exact-head local Menu restoration and an independently replayed actual-base paired study; preserve the unqualified performance policy, unstable controls and separate consumer/platform holds.
- Reconcile MSVC 14.52 Release optimization and ProgressBar pause support with current main, preserving newer Grid callback lifetime guards, accessibility contracts, CI credential hardening and all tooling checks. Existing platform, interactive and performance gates remain explicit.
- Preserve the original native qualification record while declaring its library-owned fixtures and input hashes; distinguish the executed source snapshot from the newer integration tree. Retain the API 4 selection/progress backport ancestry without changing the already integrated implementation or contracts.
- Require MSVC 14.52.x and enable explicit Release function-level linking, unused-function elimination and whole-program/full link-time optimization; forward the exact compiler and WPO policy to consumer archive builds. Qualification and measured size/runtime evidence are tracked in the active build-policy plan.
- Prepare and verify the required MSVC 14.52 toolchain in active Windows CI, with read-only local checks and refusal controls; hosted installation and native ARM64 runtime results remain separate qualification gates.
- Preserve successful Grid UI Automation selection changes when their callbacks relayout sibling detail controls; retain lifetime/model-binding rejection and cover same-pointer model rebinding.
- Add explicit ProgressBar animation pause and resume while preserving indeterminate, enabled and value state, with idle, phase, resume and accessible value-event regression coverage.

- Integrate the PR114 source-ink renderer with PR115 environment restoration and the PR116 native Menu readiness fixes while preserving merge ancestry. Renderer `src` and `include` bytes match PR114; combined CI, current-runtime, consumer and performance qualification remain pending.
- Test fixtures now restore process environment entries through the shared helper, preserving absent, empty and valued state across CI, native-scope, benchmark-gate and interactive-mode wrappers.
- Tooling environment fixtures now restore absent variables as absent, keeping the later `SkipBuild` identity stable; the focused policy suite passes 40/40 and its regression covers unset, empty and valued inputs. Native and full qualification remain separate.
- Source syntax ink can draw bounded monochrome glyph segments and whole uniform-brush proportional or color runs without changing the prepared layout. Conservative text, cluster and span guards plus runtime color-target capability checks preserve the canonical source-color fallback before painting. Broader native and consumer performance qualification remains pending.
- Require two consecutive exact physical cursor observations, 5 ms apart, before the interactive Menu fixture is ready; mismatches reset the streak within the existing observed deadline and poll budget. A hosted ARM64 ASan observation reported the target in the helper and the prior point in the independent caller read, with no identified writer. Keep the final independent caller check; no Menu/focus qualification is claimed.
- Add read-only exact-position polling to the interactive Menu test fixture, governed by an observed 100 ms deadline and 20-poll cap while preserving its single warp, independent caller verification, restoration and hover guards. Added deterministic headless coverage; native and tooling validation remain pending while the serialized SDK lane is reserved.
- Require the native Menu dismissal fixture's key post to succeed before accepting popup destruction as a dismissal, and retain the immediate Win32 error in the bounded trace when posting fails.
- Preflight observed focus on the native menu-bar host before starting the Menu dismissal popup driver, then reuse one 5 s deadline for visible popup discovery and modal-dispatch readiness. Add bounded focus/menu-stage traces to distinguish the failing setup boundary. A prior hosted Alt case timed out before posting its key; its cause remains unassigned and this change has no new native qualification yet.
- Added the SDK 4077 same-binary A/A calibration packet with source, fixture and measured-harness digests, numerical rows and provenance bindings. All 72 controls were unstable (631 of 1,872 observations out of band), so the policy remains unqualified and the archive provides no candidate or CI performance acceptance; the packet was independently audited and its focused schema and changelog checks passed.
- Add coverage that the native interactive desktop lease refuses a non-filesystem PowerShell location before launching its child and leaves the parent process directory unchanged. Focused Tooling validation covers this refusal and the filesystem-location launch; native qualification remains pending.
- Start the native interactive desktop lease in the orchestrator's current existing FileSystem directory without changing the parent process directory, so checkout-relative test inputs resolve from the selected location; add a nested-location child-process regression. Focused Tooling validation passed; native qualification remains pending.
- Four modal painted-hover Menu cases now align the physical pointer to their delivered hover point using the existing scoped fixture. Their hover, color and bitmap assertions remain unchanged; focused runtime validation is pending.
- The submenu hover-retention fixture now verifies a physical B2 starting hover and aligns the physical cursor with each delivered root, submenu, and return-to-parent point. Existing hover/timer assertions remain unchanged; hosted ARM64 ASan counterfactual execution and cause confirmation remain pending.
- The delayed submenu replacement test aligns and exactly verifies the physical cursor before each synthetic sibling hover, and retains bounded pointer and hover-state diagnostics on failure. This is test-only; the hosted ARM64 Debug case still needs a fresh run, and no product behavior or qualification status changes.
- Preserve bounded physical-pointer, setter, clipping and live-popup DPI observations when Menu hover admission cannot verify its requested point; keep the exact input predicate, timing guards and restoration behavior unchanged.
- Recorded exact-source API-4 local qualification for `4077f57d` in the active WIP plan and published the hosted native evidence for PR #107. Six local builds, all three x64 Full profiles and four authorized foreground suites pass; six hosted native profiles pass on merge tree `18be6688`. The paired gate remains inconclusive because its base policy is unqualified and 62/72 controls are unstable; PR #108 Menu and lease-restoration failures remain separate, with no performance acceptance claimed. See [the hosted CI evidence packet](Measurements/RedesignCompletion_2026-10-26/ci-4077f57d/native-and-paired/README.md).
- Record WindowHost Update-stage elapsed time on every exit, including deferred preparation and resource failure, and add native coverage for pending and completed preparation through both render entry points; native execution remains pending.
- Preserve bounded cursor-set, readback, clip-rectangle and desktop-name observations when the interactive lease cannot verify exact pointer restoration; malformed diagnostics fail receipt validation, while restoration still depends on exact physical readback.
- Align and verify the owned physical pointer for each delayed-submenu hover-test leg, with separate dispatch, hover and timer diagnostics. Keep submenu assertions and deadlines unchanged; preserve the hosted x64 Debug failure and separate ARM64 desktop-restoration failure until the revised fixture is qualified.
- Keep the owned pointer aligned with the delayed-close fixture's B2 target so a synthesized capture move cannot restore its earlier B1 hover. Preserve the existing submenu-open/close assertions and deadlines; production menu behavior is unchanged.
- Stabilize the delayed submenu hover test by placing the owned pointer over B1 when the popup opens, then requiring a real B2-to-B1 transition before asserting the existing submenu delay; focused interactive validation remains pending.
- Reasserting an adopted Markdown snapshot now cancels superseded pending parsing while retaining the same immutable publication. A retained native probe demonstrates the prior failure; the parser regression checks cancellation and wrapper identity together. Final qualification remains tracked separately.
- Add optional exact parsed-snapshot reuse for read-only Source editors. Mirrors retain their own revision/document identity while sharing completed immutable syntax; source, selection, history, scroll and literal glyph geometry stay unchanged. Independent parsing remains the fallback. API revision stays 4 under the source-coordinated additive policy; consumers must rebuild with matching headers/library because MarkdownSyntax layout changes. Native, allocation-failure, consumer and performance qualification remains tracked in the active plan.
- Publish source-bound six-profile native and four-suite foreground evidence for the merged read-only snapshot API, plus the independently replayed 144-report paired study. Native and input checks pass; performance remains inconclusive because the base policy is unqualified and 71/72 controls are unstable. Keep ARM64 initial-focus, physical IME/AT and consumer acceptance limits explicit.
- Add owner-thread read-only Source snapshot synchronization with immutable storage sharing, target-local history/revisions, independent parsing and the ordinary reset/selection path. Native/embedded source, Unicode, accessibility, glyph parity and retirement regressions accompany the API; final platform and consumer performance qualification remain open.
- Publish the merged acrylic menu fixture's local Release and six-profile hosted qualification; all 123 individual Menu cases per profile complete, including Light/Dark hover and pointer-parking checks. Retain the earlier ambiguous failure and separate ARM64 keyboard-focus/performance limits; move the completed fixture plan to Done.
- Separate Acrylic menu visual-capture readiness into modal capture, visible geometry, row hover, and shadow-margin hover clearing; add physical-pointer coverage for light and dark Acrylic while preserving the unhovered capture requirement.
- Published the final source-bound PR #102 paired packet and independent replay for SDK `2fed8246`: the provider reports zero regressions, but verdict publication and the CI gate remain inconclusive because the base policy is unqualified; 71/72 same-side controls are unstable. Earlier cohort snapshots and results remain separate, and performance acceptance stays open.
- Published source-bound DxUi 2fed local, foreground, hosted native and historical CD35 paired evidence with separate run identities and explicit qualification limits. Updated the performance spec and WIP status to clarify metric/control semantics and shared-host observer scope; paired performance acceptance, the prior ARM64 Debug Menu failure cause, physical IME/assistive technology and downstream RedTilde acceptance remain open. Local six-profile builds and x64 suites, four authorized foreground suites, and hosted native profiles passed; see the linked packets for exact boundaries.
- Skip redundant DirectWrite spacing mutations for Label typography overrides with zero character spacing, retaining cached layouts and the nonzero-spacing behavior. The unchanged-source x64 Release pixel/metric parity case passes; candidate-focused verification, the required build matrix and paired performance review remain pending.
- Enable the existing bounded pointer-route trace and check posting of the overlapping-popup test probe after merged-main ARM64 Debug exposed an accepted root switch before the existing guard; the event source remains unknown until fresh native evidence is collected.
- Explicit typography requests that normalize to a role default size and weight reuse its configured text-format cache entry while preserving style keys and the existing missing-icon fallback and creation-retry paths. The x64 Release red-baseline build passed and the focused test failed at the expected default-first pointer-identity assertion (run `20261025T154703108Z-43392-a3537c62112942ac825031f0a32759ca`), confirming the regression oracle; focused green, six-profile builds, x64 Full, and paired performance validation remain open.
- Archive the completed accessibility-coalescing hosted qualification: all six native profiles and consumer checks pass, while the paired verdict stays inconclusive under the unqualified base policy. Preserve the separately replayed controls, raw-median/archive bindings and observer limits without changing thresholds or claiming performance acceptance.
- Document the content-only accessibility coalescing qualification and publish separate privacy-safe 9a control and 1714 timer-floor evidence, correcting the b4 executable-retention statement; local x64 suites and ARM64 cross-builds pass, hosted ASan, performance policy, quiet-host and interactive qualification remain open.
- Coalesce repeated native label text, button text and toggle accessibility checks while an exact attachment publication is already queued. Keep dirty revisions, fresh owner queries and synchronous general focus updates, and retain stale-path validation for structural changes. Add focused text/toggle/focus regressions; paired performance and final platform qualification remain open.
- Merge the bounded native-profile implementation at the owner's request and investigate unstable paired controls independently. Add a separate opt-in batch timing diagnostic for the sub-microsecond clean-Prepare timer floor, preserving canonical benchmark inputs, exact budgets and raw receipts. Keep policy qualification and product acceptance distinct from implementation integration.
- Archive the final six-profile native and local build matrices, the four passing foreground suites and the fresh actual-base 78-row/144-receipt SDK study. Both measured executables and all retained artifacts are byte-verified; zero performance flags coexist with 69/72 unstable controls, observer cadence breaches and an unqualified policy. These records supersede earlier pending publication checkpoints without accepting performance or product qualification.
- Archive the corrected Tree fixture's final local qualification at `594d67fb`: all six builds, 57 ordinary x64 suite executions with zero capability skips, real ASan detection, 74 verified artifacts and 288 verified payload files. All six hosted native jobs, consumers and galleries pass separately. Hosted payload replay, the fresh actual-base study and foreground input were pending at this checkpoint; the later final-publication entry records their completion. Performance acceptance remains open.
- Make the embedded Tree badge notification regression deterministic: deliver both first statuses before holding a single unrelated event, then verify per-item pending coalescing and removed-ID pruning. Preserve the ordinary notification deadlines, exact event assertions and failed-run evidence; final matrix validation remains required.
- Give the artificially held embedded Tree badge notification batch the existing bounded UIA client request allowance, recording slow arrivals and timeouts while retaining the ordinary notification deadline and every identity, coalescing and removed-item assertion. Hosted sanitizer timing failures remain archived; fresh profile validation is required.
- Tree UI Automation exposes each row's badge description as `ItemStatus`, including dot badges. Legacy mutable models can publish a badge-only update without reconciling selection, focus, order or scroll; prepared immutable rows carry borrowed badge status in their retained source. Subscribed-client regressions cover status changes, removal, stable names, prepared status and unchanged tree structure.
- Math preparation now treats only font-local unsupported operations and reported multi-line capacity as object-local source fallback; unrelated DirectWrite and device HRESULTs, including allocation failures, retain retryable error channels. The accessible fallback explanation is cause-neutral while preserving each affected formula's exact source, title, and neighboring rich content. Injected regressions cover exact fallback/retry behavior, changed-key recovery and transient image-upload errors.
- Guard Label text and multiline setters after intrinsic-measure invalidation and accessibility publication, because embedded preparation may synchronously retire the root. The existing retirement regression covers both setters under AddressSanitizer.
- Reuse completed host message pruning across unrelated presentation changes after validating each live observer path and the final entry state. Preserve revision and reentry guards for in-progress publication; regression tests retain stale-control cleanup and expose unnecessary scans among 512 unrelated siblings.
- Consume opt-in initial root-child submission boundaries after a successful D2D draw even when presentation is occluded. Preserve pending full presentation and retry failed draws, while hidden warm frames avoid repeating intermediate Flush calls; final native and paired performance qualification remains pending.
- The native message-prune cache now validates bounded logical-child paths for retained observers, so a live control moved out through mutable child storage is pruned even without a revision change. Over-depth paths keep using full validation; focused regression coverage was added, with build and runtime qualification pending.
- Menu diagnostics retain cause-specific bounded phases for popup activation/cancel/capture loss, outside pointer input, and modal Escape/Alt/Tab/F10 dismissal; behavior is unchanged, with validation pending.
- The native host may reuse a completed interaction-pruning pass for stable message-entry state, guarded by root and observer lifetimes, interaction revision, and reentrant-pass validation. Deterministic resolver-visit regressions were added; build and runtime validation remain pending.
- Add an opt-in native swap-chain policy with at most eight intermediate Flush boundaries after visible direct-root-Panel children, followed by the final EndDraw submission, during the first full frame after buffer creation, resize, or device-loss recovery. The default remains unchanged; focused regression coverage covers ordering, reset scope, warm/partial exclusion, reentrancy, tree retirement, and Flush/EndDraw failure recovery. Build and runtime qualification are pending coordinated validation.
- Reconcile the rich-text audit and editor-plan checkpoints with the implemented bounded math and Mermaid profiles, retaining their original audit history, exact work-item ownership, unsupported outcomes and open final qualification gates.
- Preserve exact Git path identity and deterministic ordinal ordering across scoped source and changed-path discovery, independent of host filesystem case behavior; retain intentionally case-insensitive scope matching and cover case variants, rename sides, Unicode paths, and prose-stable compiled identity in tooling tests.
- Install documentation gallery tooltips after message settling and content preparation, and cover an owned-window leave interleaving with exact capture-state assertions. Native verification remains a separate gate.
- Keep the interactive lease source guard aligned with its identity-verified descendant test cleanup, while retaining the ban on process-name discovery and unrelated termination. The native self-test remains the behavioral oracle for admission, timeout and descendant completion.
- Bound interested accessibility focus updates using the existing validated path lookup, publish ProgressBar range-bound changes to subscribed clients, and refuse interactive test children when job containment fails. Regression diagnostics cover stale/hidden focus, real range events, job admission denial and descendant completion. Tooling tests also preserve later overlay edits and work in composed invocation; performance acceptance and final profile qualification remain separate gates.
- Correct structural Markdown edits, formula ownership and bounded native math/Mermaid behavior without new dependencies. Math records atom/style/limit semantics and shares parser budgets through indexed roots; rejected objects retain local source without removing unrelated rich content. Mermaid adds bounded grouped edges, proper stadiums and hollow inheritance heads, consistent state descriptions and failure-atomic allocation handling. Independent model, geometry, raster, source/history and failure-sweep regressions cover the changes; final platform and paired performance qualification remain open.
- Consumer update notices now confirm termination of an owned `gh` credential helper after its bounded timeout; deterministic local tests cover timeout, exit status, pipe draining and pin preservation without credentials or network access. Native builds and broader qualification were not run for this tooling-only change.
- Extend the rich-text audit plan with current-source RedTilde completion findings and ordered math, Mermaid, failure-containment, test and performance work. Preserve existing work-item ownership and qualification holds; no library implementation changed in this planning pass.
- Publish opaque native-run labels while retaining original process identities in private evidence, and mark the review's original trust findings as historical alongside its current partial implementation and remaining workflow requirements.
- Qualify the integrated host/control review at one exact SDK source with six builds, 69 zero-skip x64 native suite executions, two ASan probes, three isolated consumers and reviewed harness captures; preserve failed integration attempts, document the remaining workflow trust gap, and retain performance, platform, product and remaining RichText visual acceptance HOLDs.
- Retire stale retained focus and native text input when a rejected focus request names the current unavailable owner, while leaving unrelated rejected requests inside blur callbacks inert. Extend the existing native-session regression for disabled, hidden and ancestor-disabled owners, local focus state, source preservation and reactivation.
- Keep native TSF long-document edits available while enforcing the application adapter's separate 65,536-unit snapshot ceiling consistently in insertion queries and mutations. Add capacity coverage for rejected growth, oversized edits, exact-bound insertions and same-length replacements without partial edits.
- Preserve guarded same-owner Space translation before suppressing printable editor keys from application accelerator fallback; retain exact Return/Space ownership assertions and report editor, key and translated-character count on failure. Native requalification remains pending.
- Reconcile Button toggle publication with the confirmed accessibility toggle-state snapshot, and use the shared
  logical-tree membership check when capturing a keyboard dispatch owner. Existing toggle-state and stale-owner
  regressions remain enabled; preserve the first integration build failure separately from renewed qualification.
- Reconcile retained-control lifetime, focus and accessibility remediation with current rich-text presentation,
  keyboard-character dispatch receipts and preparation retirement guards. Preserve both sets of regression tests,
  including bounded text-service edits in documents larger than one edit and rejection of oversized individual edits.
- Publish the reconciled host/control review's gallery and exact local validation summary: 57 noninteractive x64 suite passes with zero skips, six native-profile builds and three exact-pin API-4 consumer fixtures. Preserve failed attempts and keep foreground, native ARM64 execution, matched performance and existing themed diagram visual acceptance explicit in draft PR #96.
- Name the frozen API revision-4 consumer fixture ConsumerApi.Tests.Revision4.cpp without changing its source bytes.
  Include consumer fixture directories in the native inventory and reject placeholder Scope names; update source/generated references and handoff links.
- Added the RichText audit remediation and completion plan with its findings register and Markdown, math and
  Mermaid completeness specification. The audit read every rich-text partition, verified bug findings with
  independent refute and reproduce passes, and maps every surviving finding to one plan item. It changes no
  library code, tests, rendering or capability status; the documented defects and stale status data remain until
  their plan items land.
- Embedded preparation now trims configured text formats before visual preparation and schedules retained visual resources for re-preparation after eviction. Added an embedded IconOnly layout regression for exact pixels, one replacement build, and warm reuse. Source checks only; SDK builds and native suites remain pending.
- Integrate shared RedTilde presentation, retained icon preparation, accessibility and pending-scroll improvements; retain the existing performance, interactive, platform and release qualification holds separately from the owner's requested merge.
- Strengthen the retained icon-layout warm-path test with cold, invalidated-key and cache-eviction factory-lookup assertions; formatting/spec/changelog checks pass, with the official SDK build and ordinary native suite still pending.
- A warm IconOnly Button visual-preparation pass now returns after the current effective format identity matches its retained key, avoiding the factory lookup and redundant post-key tree checks; configured-format cache eviction still rebuilds once for the replacement identity. Deterministic coverage checks warm factory lookup counts and eviction/rebuild behavior; no build, native qualification or performance result is claimed yet.
- RichTextEditor source-range scrolling now returns unavailable directly while prepared geometry is stale, without exception-driven handling of the expected pending state. Repeated pending queries preserve source, history, selection, scroll and preparation progress; ready range reveal, boundary, disabled and detached behavior remain covered. Static validation is prepared; build and native qualification remain pending.
- Keep embedded visual-preparation test state alive through host teardown and capture external probe state before callbacks that may retire the probe itself; assert recovered-host cancellation explicitly and retain the original reentry, scheduling and retirement checks.
- Isolate the retained icon-layout sibling visibility test on its own STA with activation blocked, so earlier headless hardware graphics do not prevent its forced-WARP host from attaching; keep the original cache lifetime assertions and bounded owner-thread cleanup.
- Embedded preparation keeps its active-call guard across the owner scheduling callback, so a synchronous callback cannot
  recursively drain another turn. Cleanup clears the guard only while the captured attachment remains current; focused
  regression coverage exercises deferred continuation and detach during the callback.
- Reuse one owner-prepared DirectWrite layout for eligible IconOnly base Buttons while preserving the DrawTextW fallback and dynamic paint state. Add exact-pixel, cancellation and reentrant embedded-host recovery coverage; consumer performance acceptance remains separate.
- Keep native accessibility mutations dirty while skipping snapshot loads, focus-path searches and new flush posts when no provider or UIA listener is interested; preserve existing queued publication and interested focus behavior. Extend deterministic coverage for late provider queries, retained-provider freshness, queued flushes and diagnostic attachment isolation. Current source awaits build, native and performance validation; prior private pilot results do not establish a macro performance benefit.
- The canonical benchmark retains its logical evidence path and passes only the native Windows argument in extended-length drive/UNC form. Focused tooling fixtures cover long Unicode paths, idempotent conversion, before/after attestation and unchanged failure propagation; native qualification remains separate.
- Forms test fixtures now complete cooperative embedded preparation before reading text snapshots after initial layout or reflow. The embedded contract and test guidance clarify that `Prepare` may return `S_FALSE` while owner-driven content preparation remains pending.
- Complete quiet document presentation with shared heading margins/container indentation, one canonical Tree row layout for paint and exposed geometry, subdued tree decoration, accessible state dots and subtle idle splitters. Preserve real blank-source caret sites, full resize hit targets and high-contrast affordances.
- Add opt-in subtle, outline and underlined-tab button presentation with leading icons and keyboard hints, frameless hierarchical trees and document-editor focus-chrome policy. Existing control defaults and high-contrast behavior remain intact; RedTilde adopts the changes through an exact SDK pin with its own harness verification.
- Separate official SDK builds from receipt-verified Full native qualification in CI, with finite build/runtime ceilings
  and unchanged native watchdogs, assertions and consumer scopes. Reject invalid v2 SkipBuild identity before native
  probes and self-checks; add bounded top-level phase diagnostics and fixtures for gate refusal, workflow dependencies,
  and output/exception preservation. Prior timeout evidence remains failed; fresh complete CI qualification is required.
- Complete scoped rich-editor presentation qualification at exact producer `38ec36be`: six builds, 74 zero-skip successful x64 suite executions, separate real ASan detector failures and reviewed gallery continuation. Publish Markdown integrity summaries while preserving raw evidence privately; paired performance-policy, physical input, native ARM64 runtime, consumer, CI and release acceptance remain open.
- Avoid clearing untouched DirectWrite drawing effects during rich-text rasterization while preserving restoration after attempted or failed effect changes and ordered overlapping underlines.
  Extend native pixel, source geometry and shared-layout lifetime regressions for plain, excluded and partially applied ink. Paired performance acceptance and parent platform/input qualification remain separate gates.
- Keep unmodified Space, like Return, owned by active native IME composition before command-pump translation or retained TextField/RichTextEditor key callbacks. Strengthen the foreground-gated regression for both controls, including no queued activation character and exactly one ordinary Space insertion after composition ends; native validation remains pending.
- `RichTextEditor::SetOnSelectionChanged` now tracks the source revision as well as selection endpoints and gesture state. Distinct non-notifying text-service preview/cancellation source revisions notify consumers even when the ACP is unchanged; identical reimports stay silent and transient input remains outside committed history. Added same-anchor preview, deduplication, cancellation and commit-order regression coverage. Preliminary x64 Debug build passed with zero warnings/errors and EditorControls passed with zero capability skips against the implementation/regression snapshot (compiled digest `5f0187150cb231028b07133ab37b12d6cd4097914639c1bbd371114769a964ad`). A comment-only public-header clarification followed that run; final clean-source six-profile and consumer qualification remain pending.
- RichTextEditor now invokes the committed text-change callback before publishing the corresponding selection callback when both are registered, so consumers can derive facts from the current source; selection-only and non-notifying text-service updates remain immediate. Added callback-order, reentrancy, rebind, retirement, and transient-import regressions. Build and runtime qualification remain pending.
- Measure semantic spacing with complete content frames and equal-font line advances while retaining exact source-caret and history checks. Use the existing lifetime-token test helper for the capture-transfer regression, keep callback/model state alive through host teardown, and give the Separator fixture its required explicit layout extent.
- Add optional shared semantic paragraph/list spacing with legacy defaults, real blank-source caret credit to avoid doubled margins, exact source/navigation/history preservation, cooperative native line-height measurement and bounded opt-in metadata. Extend native/embedded metric, empty-site, option and allocation-failure oracles; the gallery presentation opts into one body line and a 10-DIP list minimum. Final profile/resource/gallery qualification remains required.
- Label typography/font-role and Separator orientation setters stop after embedded measurement scheduling retires their
  control. Tree single-click capture handoff publishes state before synchronous native capture transfer and revalidates
  lifetime and host ownership before continuing. Focused embedded retirement and capture-transfer regressions cover
  these callback boundaries; broader qualification remains in the owning test receipts.
- Give the presentation gallery editor logical focus without desktop activation and require its caret-link underline and visible native search-highlight bounds before capture.
- Fit the theme-preview button inside its gallery tile with a containment check, and expose the rich editor's caret underline and Search highlight in the presentation exhibit. These are harness fixture changes; the shared library inputs and RedTilde's tested production pin remain unchanged. Preserve original native-suite evidence separately from regenerated gallery artifacts.
- Keep local and explicitly enabled remote image-source admission able to unwind allocation failures in MSVC Debug by constructing optional string returns directly. The per-allocation fault sweep covers mixed local/remote admission, prior snapshot preservation and successful retries; full profile qualification remains pending.
- Add canonical native Return/Space pretranslation dispatch and explicit embedded key/character receipts so command activation cannot type its character into a successor editor. Keep standalone text input independent, isolate reentrant permission, and reject retired, stale or foreign owners. Update native modal/test pumps, the embedded example and input contracts; qualification remains separate from physical IME and native ARM64 execution.
- Correct typography regression fixtures to compare independent DirectWrite metrics, include antialiased icon ink and isolate the WARP owner from earlier thread graphics policy. Prepare embedded focus before reading caret geometry and allow synchronous refreshed text-layout caches; production behavior is unchanged.
- TextField now exposes an idempotent, validated shared font-role override used by measurement, rendering, caret and hit-test geometry, scrolling and text-service geometry; Body remains the default, and changing the role invalidates shaped layouts while preserving draft, selection, history and active composition. Regression coverage includes native and embedded geometry, composition preservation, and embedded-owner retirement during invalidation; platform qualification is recorded separately.
- Add shared rich-editor presentation options, source search highlights, active-paragraph focus styling, prepared Source syntax ink and opt-in hover/caret link underlines. Defaults retain existing editor presentation; high contrast keeps persistent link cues and system Source ink. Canonical selection notifications cover keyboard, native text services, UI Automation and pointer gesture completion without consumer control subclasses. Source/history, geometry, native/embedded UI Automation and owner teardown are covered by focused regressions; profile and performance evidence remain explicitly scoped.
- Add explicit, default-disabled HTTP(S) image request admission with typed immutable sources. Opt-out immediately cancels remote work and evicts its pixels while preserving local jobs/completions and document history; network transport remains consumer-owned. Focused native policy regression coverage is added; profile qualification is coordinated separately. Existing gallery fixtures remain local-only, so this policy change does not alter their pixels.
- Add a catalogued noninteractive Separator, bounded Label and Tree typography overrides, and opt-in three-swatch Button previews. Focused regression coverage and native/embedded validation are pending; default Label/Tree/button rendering remains unchanged unless opted in.
- Reject incomplete or corrupt desktop-lease receipts, failed or mismatched child execution, and unverified restoration through the shared PowerShell validator; retain truthful absent-focus diagnostics and require recorded focus for full focus-round-trip qualification. Native result-write failures now return exit 27. Desktop-free protocol tests cover truncation, corruption, child mismatches and restoration limits; physical input remains separately authorized validation.
- Add opt-in consumer-owned Button TogglePattern state with persistent selection visuals, Tree single-click row invocation, and optional primary-button palette colors. Focused UIA, Tree and theme tests were added; candidate validation is pending because the shared source tree is waiting for a coordinated build.
- Add an optional validated Button content font size for exact consumer chrome labels and line icons, sharing host-cached typography across intrinsic measurement and every Button variant while preserving defaults and internal chevrons. Native tests cover actual glyph scaling, default restoration, invalid/idempotent sizes, cache and device-generation stability, and embedded measurement/retirement callbacks.
- Verify retained run inventories using fresh pinned-handle metadata and stable path/stream ordering; preserve before/after move diagnostics and exact safety checks, with stale-metadata and reversed-enumeration regressions.
- Execute filesystem preservation regressions on Windows, explicitly reporting their coverage as not run in the Linux validator; keep all Windows identity, stream, ACL and reparse-point controls enabled.
- Preserve unique successful, failed and interrupted test output in verified per-run evidence; retain shared read-only payloads and existing qualification checks.
- Content-audit all 754 RedPrism qualification archives and preserve their distinct receipts and paths while
  consolidating 9,382 verified duplicate payload copies into read-only shared storage; independently verify every
  path, retained hashes, live references and the focused ReFS sandbox behavior, with original metadata journaled.
- Preserve deferred embedded preparation scheduling from current main: root replacement requests coalesce after callbacks unwind,
  while unchanged content preparation failure remains dirty without automatic retries. Extend both regression scenarios.
- Reconcile wildcard test-scope rules with contextual native filenames. Batch inventory pattern checks and stop at the first match,
  preserving scalar matching, directory boundaries, Unicode and case behavior. Native scope selection remains conservative.
- Reconcile the retained review remediation with current main: preserve rich-content preparation, semantic text ranges,
  source-only pending input, current Menu behavior and native allocation-fault/resource fixtures. Keyboard dispatch may
  continue through unrelated geometry invalidation while text-service publication retains its stricter coherence checks.
  UI Automation actions share a named-exception boundary and preserve rich selection/scroll actions. Replace placeholder
  native test scopes with component contexts and retain a historical rename map. Qualification and consumer gates remain
  explicit in the active review plan; this change does not activate the private bounded-repaint or consumer migrations.
- Measure wrapped text without the space that ends each wrapped line (the later merges' review, N-17). That space
  hangs past the width the text wrapped to, so a wrapped `Label` or multiline `Checkbox` measured wider than its
  constraint and reported overflow at a width that holds every line; text on one line keeps its trailing space.
- Publish the UI Automation state that keyboard and mnemonic actions change (CR-12 of the 10 October review): a toggle,
  checkbox or radio button changed from the keyboard reports its new state, an indeterminate checkbox reports
  Indeterminate, and an embedded host keeps its coherent prior snapshot when a model getter throws while it publishes
  (CR-17). The native host also republishes after each deferred layout pass, so bounding rectangles match the arranged
  controls.
- Let the paired gate take its trust anchor from the workflow and add CODEOWNERS (Q12, CR-29 and N-20 of the 10 October
  review). The verdict, both scope steps and the aggregate check accept the pull request's base and merge commits as the
  workflow names them: a summary that records other commits is invalid evidence, the named base supplies the trusted
  policy and judge, and a scope computed for another merge ref fails its step. The measured tree's judge is hashed
  before anything loads it, and only the trusted tree's copy of the approved source runs. The verdict can judge the
  single run of a downloaded artifact and write its verdict elsewhere, and the aggregate check verifies that a measured
  pull request compared exactly the named pair and that a separate verdict job passed it. `.github/CODEOWNERS` names
  `@eric-jesover` for the workflows, `Tools`, the performance scripts and the agent instructions, and a tooling test
  keeps every such path owned. The workflow switches to running the gate from the base commit in a follow-up change.
- Harden window trust, composite parts and embedded event delivery (CR-18, CR-28 and the later merges' review). Another
  process can no longer detach a host with the well-known process-exit message, which now carries a per-process nonce,
  nor make UI Automation use a pointer it wrote into the host window's property. NumericStepper, ColorPicker and
  TagPicker keep their own parts through `TakeChild` and `ClearChildren`, which had left their part pointers dangling.
  An embedded view's UI Automation update raises the selection and focus events pending since the last update even when
  an uncached GridPattern `GetItem` published in between. `format.yml` never pushes formatting to `main`.
  A FormField hides an empty label, so its editor's `LabeledBy` never names an element without a name, and unchanged
  Toggle state labels no longer relay out.
- Let the native text store edit long documents and re-advise its sink (the later merges' review, CR-22). One TSF edit
  still inserts at most 65,536 UTF-16 units, but a multiline field longer than that no longer refuses every IME, emoji
  or dictation edit; the documented 65,536-unit ceiling of the embedded transport is unchanged. `AdviseSink` lets the
  advised sink advise again to change its mask and refuses another sink with `CONNECT_E_ADVISELIMIT`, as the
  `ITextStoreACP` contract requires, instead of failing both.
- Give screen readers a TabControl's tabs (CR-27 of the 10 October review). A TabControl is now a Tab element whose
  children are its visible tabs, TabItem elements named by their titles; its page follows it, as a property sheet's
  strip and page do. The selected tab is its single, required selection: UI Automation's Select chooses a tab as a
  click does, SetFocus also focuses the tab control, and a focused tab control reports its selected tab as the focus.
  A change of tab raises the selection events, and adding, closing, hiding, moving or renaming a tab invalidates the
  structure. The tabs used to be no elements at all. A tab control's selection, close-request and closed callbacks no
  longer end the process when they throw; a close request that fails keeps the tab.
- Bring the control documentation in line with the code (the later merges' review, CR-36). A described menu entry's
  UI Automation name is its label or `accessibleName` and its secondary text is HelpText, so the sample no longer
  speaks the path twice; the Tree example reports the primary selected member, not the focused row; the Grid entry
  documents the Ctrl+C format and the separate focused-row calls, and the Tree entry its silent focus setter.
- Fix smaller interaction and publication defects (CR-25 to CR-27 of the 10 October review). A dragged tab moves past a
  neighbor only when the pointer crosses that neighbor's midpoint, so it no longer swaps the moment a drag starts,
  flips back and forth, or stops short of the last slot. A StackPanel extent no longer passes to a control created at a
  destroyed child's address, a Grid keeps its rows' UI Automation identity when its delegate changes, and wheel
  scrolling and DPI changes republish UI Automation geometry. The raw-message diagnostic trace costs nothing unless a
  diagnostics sink listens.
- Share one focus-ring rule between Tree and Grid rows (the later merges' review, N-21). Both now resolve the current
  row's ring color and visibility through `ResolveRowFocusVisuals`, so the two controls cannot drift apart; no pixel
  changes.
- Document that a host owns its root's bounds (the later merges' review, CR-26). A window host sets them to its client
  area when it installs the root, resizes, changes DPI and paints, and an embedded view sets them at every
  preparation; an application insets content inside the root. A window-host test pins that an inset root is given
  the client area again at the next paint.
- Give screen readers radio buttons and tree expansion (CR-27 of the 10 October review). A RadioButton is now a
  RadioButton element with the SelectionItem pattern, selected while it is checked, instead of an invokable Button:
  Select chooses it as a click does, and every change of choice, including `SetChecked` and `SetSelectedIndex`, raises
  ElementSelected and the IsSelected changes. A RadioButtons group publishes a change of choice once. A Tree item that
  expands or collapses raises its ExpandCollapseState change, and the rows it shows or hides invalidate the structure;
  before, neither was raised and a client kept the old rows.
- Report the focused item's expansion in a tree with prepared accessibility rows (the later merges' review, CR-27). A
  prepared source is never traversed, so such a tree raised only the structure change when a row expanded; it now also
  raises the ExpandCollapseState change of its focused item before or after the change, the item a key, an expander
  click or the focused row's ExpandCollapse acts on, read from both sources with `FindItem`.
- Tell screen readers where a radio choice or a tab stands (the later merges' review, CR-27). A choice in a
  `RadioButtons` group reports its place among the group's present choices, and a tab its place among the visible
  tabs, as UI Automation's PositionInSet and SizeOfSet; under the window's flat root a screen reader would otherwise
  count every radio button in the window as one set.
- Keep pointer gestures with the control that owns them (the later merges' review, N-19). A right-click while a
  slider's thumb is held no longer ends the capture or, in a ScrollPanel, hands the gesture to the control under the
  pointer, which had left the slider dragging under a plain hover; the capture lasts until the gesture's own button is
  up. A right press that focused a control in a ScrollPanel without opening a menu no longer blurs it again. A second
  right-click within the double-click time opens a Grid's, Tree's, ComboBox's or scrolled control's menu again, and a
  second click on a Tree's or ScrollPanel's scrollbar track pages again instead of being dropped (and, in a
  ScrollPanel, clearing the focus). A page transition begun or left running while its page host was hidden resumes when
  it paints, instead of holding the incoming page invisible; an open ComboBox list no longer keeps frames ticking. A
  keyboard context menu opens inside the visible scroll viewport and at the right edge in a right-to-left layout, and
  Grid and Tree resolve menu anchors through the virtual `ResolveContextMenuAnchor`.
- Keep cross-thread requests from waiting on each other or holding the registry (CR-28 of the 10 October review). Two
  UI threads that ask for each other's window providers at once now answer each other: a sender goes on answering the
  messages sent to its own windows while it waits, where both used to wait out the five-second timeout and fail. A
  request that times out, a provider request or a UI Automation action, gives back its payload slot and the provider
  references it held, instead of keeping one of the process's 128 slots until the unanswering window answered or was
  destroyed; a late delivery then runs nothing.
- Expose a PageIndicator to screen readers (CR-27 of the 10 October review). An indicator with at least two pages is
  now a Slider element whose RangeValue is the page, from 1 to the page count; UI Automation's SetValue chooses the
  nearest whole page as an arrow key does, and a change of page republishes. The indicator was no element at all, and
  the English "Page 2 of 5" it set as its accessible name, replacing the application's, never reached a client; it
  leaves the name to the application now.
- Fix defects found reviewing the layout, forms and input merges of 11 to 17 October.
  - A layout that fails (an oversized paste, an unsupported child) keeps its previous geometry and the window still
    paints, reporting the failure once through the diagnostics sink, instead of leaving the window unpainted.
  - A FlexPanel or FormPanel below a hidden plain container is laid out when the container is shown; a fixed-size Flex
    child no longer fails layout at inexact origins; removed children and fields no longer count against the 1,024 and
    256 limits; a RadioButton measures the chrome it paints.
  - A text or validation change inside a form no longer makes an embedded host drop the next keys or characters (the
    second half of a surrogate pair included): keys, characters and text services reach the focused control between
    preparations. Unchanged FormField setters are no-ops.
  - FormField parts moved out of a field are no longer dereferenced, a smaller `SetEditorPreferredSize` shrinks the
    editor, and an editor that leaves its field takes no label, help text or automation id with it.
  - A Grid sort glyph settles, so later animations stop repainting the grid and the old column gives its title back.
  - A secondary press whose handler ran a blocking context menu, or opened a popup, no longer leaves a stale capture;
    a ScrollPanel's forwarded gesture ends when its capture goes away silently; printable keys typed into a focused
    editor no longer reach the application's key fallback; `Checkbox::OnMouseUp`, `OnKeyDown` and `OnMnemonic` are
    public again.
  - Tree and Grid clicks hold their row by stable id across focus handlers, a Grid right-click menu opens for the
    pressed row, and a published refusal of a Tree expansion makes the UI Automation request fail.
- Keep the ampersands of a converted native menu entry (CR-20 of the 10 October review). `ConvertNativeHMenuToFlyoutItems`
  stripped them, so `E&xit` answered to E instead of X, `R&&D` showed `RD` and `Save && Close` lost its ampersand and
  took a space as its mnemonic. The popup now decodes the label as it decodes any menu text, so an explicit mnemonic
  wins over an inferred one; a menu bar title keeps its separate mnemonic as before.
- Fix menu keyboard defects (CR-21 of the 10 October review). In a right-to-left menu, Right after a submenu closes only
  that submenu instead of also switching to the previous root menu, and Left on a submenu row without a submenu moves to
  the next root menu, as Right does left-to-right, instead of closing the submenu. A slider row's mnemonic moves the
  keyboard selection to the slider, where the arrows choose a stop and Enter commits it, instead of invoking a command
  and closing the menu. AltGr (a right Alt with Ctrl down) keeps the menu open, so its characters can be mnemonics; any
  other Alt still dismisses it. A menu that another thread's message dismisses ends its loop at once instead of waiting
  for input.
- Owe the interactive suites a run when their shared paths change (the later merges' review, CR-30). A change to the
  window host, the TSF text store or the UI Automation providers now reports INTERACTIVE_NOT_RUN for Menu and
  NativeTextInput (the text store for NativeTextInput alone), as menu and native text-input changes already did, and
  the scope manifest no longer repeats its NewControls rule.
- Check the hosted ARM64 desktop preparation's precondition on every machine (the later merges' review, N-20). The script
  now takes its whole decision from `Test-DxUiHostedArmDesktopRunner`, whose tooling test refuses each missing or wrong
  GitHub marker, a lowercase runner architecture and an x64, x86 or Arm system; before, an x64 machine refused through
  the system architecture alone, so the marker checks were never exercised off ARM64.
- Read the retained hosted A/A sets from test fixtures (Q11 of the 10 October review). `Test-BenchmarkGate.ps1` took
  their summaries and controls from the two `reports.zip` archives under `Measurements/HostedPairedGate`, which leave
  the repository with the other raw evidence. The fixtures hold only what the gate reads of a run, with a README that
  names each archive and its SHA-256.
- Let screen readers move through a grid row reached outside the viewport (CR-19 of the 10 October review). A row that
  GridPattern's `GetItem` materialized offscreen now has its cells as children, and those cells are siblings, as on
  screen; before, a client could read only the one cell `GetItem` returned. Acting on rows outside the viewport still
  needs them scrolled into view.
- Give the Grid a visible keyboard focus model (CR-7 to CR-11 of the 10 October review). The focused row draws its own
  focus ring during keyboard use, Ctrl with any movement key moves only the focus, and Ctrl+Left and Ctrl+Right choose a
  current column that the focused row outlines (a one-column grid leaves both keys to the application). With no focused
  row the keys start from the last selected row; `SetSelectedRowIds` selects rows silently and focuses the last one. F1
  is no longer taken: `InspectFocusedCell` and `IsFocusedCellClipped` let the application offer inspection as a command.
  A touch double-tap activates a row again, Ctrl+C with nothing selected is left unhandled, and a focused row can no
  longer be re-seeded by a data refresh after the application cleared it.
- Make a grid's UI Automation follow its column display order (the later merges' review, Q15 and CR-19). After a
  column reorder, `GetItem`'s column, `GridItem.Column`, a row's cells and the words of its name, and the column headers
  follow the order the headers, pixels and Ctrl+C use, so a screen reader names the column the user sees; the
  application's delegate calls keep model indices. Every column has a header element, rows and cells have ScrollItem,
  and SetFocus or Toggle on a cell of a scrolled-out column or an offscreen row scrolls it into view first instead of
  failing.
- Fix the paired gate's reported defects (CR-30, CR-31 and N-20 of the 10 October review). A rise of an exact budget's
  raw-round maximum alone, which only the paired-block judge regresses, reaches the verdict table instead of making the
  run inconclusive with no table, and any other judge disagreement names its metrics. An exact budget's change is that
  of its medians, not always 0.00%. The legacy rank test counts in doubles, so nineteen and twenty blocks no longer
  overflow. A non-ASCII library input no longer breaks the source fingerprint, committed judge, policy and assignment
  sources are hashed from their exact bytes, and measured paths match in any case. `test.ps1 -Interactive` starts the
  lease attached to its console, so Ctrl+C reaches the lease, which restores the desktop, instead of PowerShell ending
  it. PrePush delegation binds the workflow, the scripts and modules that decide its coverage, and the coverage claimed,
  not the workflow alone.
- Read a pull request's changed paths as git stores them in the benchmark gate (the later merges' review, N-20).
  `Get-PullRequestChangedPaths` now reads `git diff -z` as UTF-8, so a library file whose name git would quote, or
  whose non-ASCII name the console's code page would misdecode, still counts as a measured change instead of letting
  the pull request skip the paired benchmark.
- Keep a FormField's own parts (the later merges' review, N-18). `TakeChild` no longer takes the label, description or
  validation out of a field, which had left `SetLabel`, `SetDescription` and `SetValidation` without a part to show for
  good, and `ClearChildren` removes the editor and other additions only, keeping the parts' text and state, so the field
  takes a new editor as it was; swapping editors no longer leaves empty child slots behind. The FormField note and the
  control guide now say that a new error is not announced on its own: the application raises
  `RaiseWindowHostAccessibilityNotification` when it should be spoken.
- Keep focus requests and application exceptions from breaking the host (CR-23 and CR-24 of the 10 October review). A
  blur handler that asks to focus a disabled or hidden control no longer cancels the focus change it runs inside, which
  left nothing focused. A Tab boundary callback, a custom control's hover or move handler, or a Tree focus delegate
  under UI Automation's SetFocus that throws is contained instead of ending the process, and UI Automation `SetValue`
  refuses an oversized string before copying it.
- Lay an embedded view out again after `EmbeddedHost::ReplaceDevice` (the later merges' review, N-17). The replacement
  brings another text factory and invalidates the cached measurements, but requested no layout, so intrinsic content
  kept its old geometry until some other change asked for one; the next preparation now remeasures each visible leaf
  once, as a DPI change does.
- Add `Panel::CompactChildren()` (the later merges' review, Q16). `TakeChild` keeps leaving an empty slot so indices stay
  valid while an application takes children in a loop; a panel whose children are swapped for a long session now
  removes those slots explicitly, in order, once it holds no index. A flex panel keeps each child's options through it
  and a radio group its choice, and the accessibility tree is republished with the new paths.
- Harden CI: no checkout keeps the job's token in the workspace, and a hosted ARM64 desktop that cannot be prepared
  fails only the foreground suites instead of stopping every suite before it runs.
- Contain the last application callbacks that could terminate the process from a window host or a text range (the
  later merges' review, CR-24). A control whose mnemonic or character handler throws has the key taken instead of
  ending the process, a throwing `Tick` stops the tree's ticks until a control asks for animation again, and a text
  range's `Select` and the line and bounds work it sends to the window's thread fail with `E_FAIL` behind the same
  boundary as every other UI Automation action. The hosting guide and the input contract now state the policy: code
  that DxUi calls throws only `std::exception` types.
- Count the benchmark's allocations with one instrument on both sides (CR-31 of the 10 October review). The replaced
  allocation functions and their counters moved from `Embedded.Tests.Embedded.cpp` into
  `Tests/Embedded/Embedded.Tests.BenchmarkInstrument.h`, a benchmark input: a receipt's `benchmarkSha256` covers it, a
  paired run copies it onto both trees and the profiling identity includes it, so a change to the instrument can no
  longer move an exact allocation budget unnoticed. A base that predates the header still counts with its own copy.
- Contain a throwing application callback under a UI Automation action (CR-24 and A5 of the 10 October review). A
  Toggle, Invoke, SetValue, selection, expansion or focus request whose callback, delegate or model getter throws now
  ends with E_FAIL (E_OUTOFMEMORY for an allocation failure) and a diagnostic, whether it ran on the window's thread or
  was dispatched to it, and the view republishes what the action left. The actions were `noexcept`, so such an
  exception ended the process from a screen reader's command. Callbacks should throw only `std::exception` types; one
  of another type is contained at this boundary alone.
- Give every control one animation clock (Q14, N-14 and N-15 of the 10 October review). `ControlHost::GetAnimationTickMs()`
  is the host's animation clock: natively the UI thread's dispatcher timeline, and embedded a timeline that
  `AdvanceAnimation` advances by the difference between consecutive application ticks, standing still while the view is
  idle, hidden or zero-sized. Every transition stamps it and `Tick` receives it. With an application clock below system
  uptime, the Grid sort glyph no longer animates forever, a Tree expansion no longer freezes and a view's first tooltip
  shows after its delay; with a clock above uptime, a Button hover no longer completes at its first tick; at any epoch a
  caret restarts visible after typing. Natively, a transition started after the dispatcher lost a stall no longer stands
  still for the lost time. A Tree expansion requested through UI Automation asks for its own ticks, and a tooltip's hide
  delay saturates instead of wrapping.
- Stop AltGr characters from running editing shortcuts, and let a non-focusable TabControl remove a focused page (CR-13
  and CR-14 of the 10 October review). AltGr arrives as Ctrl+Alt, so a Polish ą no longer selected all the text before
  replacing it and a Czech @ no longer pasted, in a TextField or an editable ComboBox. `RemoveTab`, `TakeTab` and
  `CloseTab` on a TabControl that cannot take focus now clear the focus held in the page instead of silently keeping
  the page.
- Leave Alt characters to the system (the later merges' review, Q7, CR-13 and CR-22). A window host no longer types a
  `WM_SYSCHAR` that names no mnemonic into the focused editor: it reaches `DefWindowProc`, so Alt+Space opens the window
  menu and a menu bar takes its access keys, as over a Win32 edit control. `TextField` and `ComboBox` type no character
  that arrives with Alt alone, while AltGr, which arrives as Ctrl+Alt, still types.
- Treat the content of a `PageHost` page as part of the window (CR-6 of the 10 October review). A field on a page gets
  its native text-input session (TSF, IME, emoji panel and system caret), Tab reaches the page's controls, and they have
  UI Automation elements and label names. Every tree walk now goes through logical children: the private Panel-only
  copies in native text input, the text store, Tab order, the ComboBox scroll-container lookup and the UI Automation
  builder are gone, and so are two duplicates of `IsControlInTree`.
- Fix three crashes and a stalled publication found by the 10 October review. `WM_GETOBJECT` returns the window root even
  when a publication cannot finish, instead of dereferencing a null root. A Grid row that a UIA client fetched and an
  ordinary refresh then deleted, or that the model cannot read, now drops only that request rather than failing every
  later publication. `WM_CAPTURECHANGED` no longer reads a hovered control that a capture-loss callback destroyed.
  `Panel::TakeChild` tells every enclosing panel through the new protected `Panel::OnDescendantDetaching`, so a
  `ScrollPanel` ends the hover and gesture of an inner control that leaves it, and it never dereferences one that is gone.
- Keep Tree and Grid gestures going after application callbacks that refresh the model or change another control (CR-5
  of the 10 October review). A selection callback that enables a toolbar button no longer drops the later set and focus
  reports, the right-click menu, the reveal, the row drag or the checkbox toggle, and UI Automation Select and
  AddToSelection report success. A delegate that publishes with `NotifyDataChanged` keeps the tree's expansion animation
  and lets `ApplyGroupLayout` restore every group. A focus handler that moves, scrolls or mirrors the clicked control
  itself still consumes that click.
- Add an indexed WIP plan from a lead-verified review of the 30 September - 10 October merges (#29-#71), centred on the
  #70 remediation and the #69 Grid automation: three crashes reproduced with nonactivating tests and AddressSanitizer,
  gesture, PageHost, Grid focus-model, text-input, menu, embedded-host and CI defects with fixes, simplification
  proposals and the developer's open questions, with the reproduction tests kept as a patch beside the plan.
- Inventory 13 existing project `.Perf` roots and remove 679 SHA-256-verified redundant cache files in 114
  directories, preserving retained build archives, unique qualification evidence and active targets; verify all
  22 live junctions and fresh ReFS success plus the expected NTFS capability skip, with prior runs preserved.
- Restore the main-qualification packet's summary-only publication boundary: preserve and SHA-256-verify all 396
  originals privately, inventory 395 raw files publicly, remove their redundant copies and 25 empty folders, and
  document genuine measurement metadata and consumer path-length requirements without changing qualification gates.
- Require explicit user authorization for each exact project-specific `.Perf` root, keep other generated output inside approved workspaces, and preserve evidence and live references during artifact cleanup.
- Record PR #88's verified post-merge results and remaining ARM64 focus-restoration limitation, preserving all 20 qualification HOLDs, deadlines and thresholds.
- Resolve explicit relative Changes roots against the current PowerShell location; regression coverage verifies validation, preview and folding leave a different process-directory checkout untouched.
- Keep new entries under Unreleased when a released heading uses a tab separator, and terminate an owned timed-out tooling fixture child tree before cleanup. Add independent released-heading and process-timeout regressions, and preserve the concurrent top-level drive-root guidance layout.
- Add explicit native-host WARP selection with shared-thread policy inheritance, conflict refusal and device-replacement coverage for deterministic consumer validation.
- Standardize the Changes workflow across DxUi, RedSalamander, RedXe, RedPrism and RedTilde with shared validation, safe folding and behavioral fixtures. Fold before PrePush/final handoff and immediately after integration, even for one fragment; retain native and product qualification as separate gates.
- Add the owned Unicode RichTextEditor core, lossless CommonMark/GFM analysis,
  retained native/embedded editing and accessibility, bounded semantic previews,
  native image rendering and document-relative image/file-link paste. Specify
  pending file drag-and-drop and consolidate validation into a concise summary;
  performance acceptance and remaining extension/platform/product gates stay open.
  Add relocated rich-sample checks and share/preflight paired benchmark build
  configuration while preserving original contexts and refusing mismatches.
  Retain original hosted benchmark outputs and continuous host observations;
  prepare fresh A/A calibration and an independent policy-review proposal.
  Initialize missing menu pointer history at capture to preserve keyboard selection
  under stationary messages, with sent/posted root/submenu regression cases; keep
  delivered movement history intact. Retain complete native/consumer coverage with
  finite cold-build CI windows; per-test and performance budgets are unchanged.
  Seal and replay the three-scenario same-binary A/A study, keeping its unstable
  controls and policy HOLD explicit. Require machine-wide build-free admission
  for controlled local profiling and preserve rejected under-load attempts.
  Preserve raw unqualified child output before replacing a foreground-launch
  failure log; keep current receipts failed and retain earlier originals separately.
  Run state-probe and shortcut-layout checks in fresh bounded foreground attempts
  with controlled loss regressions. Recover the hosted warning before each child
  using the existing guarded input path; retain ordinary local behavior, deadlines,
  failed evidence and the independent performance-policy HOLD.
  Save the five-profile native pass and unresolved ARM64 Debug sibling-hover
  investigation in the WIP resume checkpoint, retaining original evidence and
  the independent performance-policy HOLD.
- Extend RichMarkdown with source-backed inline/display mathematical objects and bounded native state/class diagrams. Keep CommonMark/GFM grammar unchanged, reject unsupported notation as exact source, budget each mathematical text layout, and cover native/embedded presentation and source history.
- Record PR #87's verified post-merge native/consumer evidence and remaining ARM64 focus-restoration limitation, preserving all 20 qualification HOLDs, deadlines and thresholds.
- Keep native TSF reconciliation notification counts scoped to the current generation-tagged turn, with bounded diagnostics and queued-geometry regression/counterfactual coverage; qualification gates, deadlines and thresholds remain unchanged.
- Record PR #85's passing post-merge native and public-consumer evidence, retaining the three shared ARM64 leases' unverified focus restoration, the inconclusive paired result and all remaining qualification gates and unchanged thresholds.
- Guard the complete native IMM eligibility sequence and distinguish initial activation refusal from a held foreground attempt, with deterministic preview-loss and undo-setup regressions. Preserve activation deadlines, attempt bounds, text-input assertions and all remaining qualification gates and thresholds.
- Prioritize registered menu-bar hover input before popup paints, with bounded hover-switch diagnostics and a deterministic pending-paint regression that preserves the 900 ms guard and all remaining qualification gates.
- Record bounded pre-confirmation focus capture reasons and immediate query errors in desktop-lease logs and child receipts, with deterministic capture, restoration read-back and receipt-validation regressions. Keep unrecorded focus unverified and all remaining qualification gates and thresholds unchanged.
- Separate Menu witness creation from activation, reacquire the owner after setup, service sent callbacks under the existing absolute deadlines and wait for actual thread exit. Add bounded native/UIA setup diagnostics and deterministic readiness, loss-accounting and teardown regressions; retain unresolved failures, qualification gates and unchanged thresholds.
- Record PR #80's paired-control and judge-disagreement investigation, retained timing/memory witnesses and
  concrete ConsumerUiQualification next steps, preserving all open gates and existing thresholds.
- Share menu fixture discovery of visible owned popups and establish modal dispatch readiness within the probe fixtures' existing discovery budget. Cover hidden and visible initialization deterministically, retaining probe deadlines, qualification HOLDs and existing performance thresholds.
- Record the bounded timing and memory attribution pilot, its observer/capture/allocator evidence and remaining
  ConsumerUiQualification investigations, keeping qualification gates open and thresholds unchanged.
- Record ARM64 lease focus evidence, three shared snapshots behind six child receipts, and bounded capture-reason diagnostics and native focus follow-up steps while preserving all remaining qualification gates and thresholds.
- Correct PageHost keyboard/UIA logical traversal, PageHost/Slider embedded animation epochs, native caret/key routing,
  scrolled secondary clicks, supplied-context teardown and extracted RadioButton group lifetime; add behavior
  regressions, make test-filter source checks non-vacuous, regenerate the CI documentation gallery before upload,
  reconcile completed-plan links and centralize shared qualification ownership without closing consumer gates.
- Record exact merged-main six-profile CI and approved x64 menu-resource qualification receipts, while retaining unstable performance-policy and remaining ARM64/physical-input gates.
- Record the normal S0-S2 remote-main merge, complete final PR evidence, independently replayed performance decisions and reviewed six-profile functional/gallery results; retain S3-S7 proposals and failed/incomplete policy, ARM foreground/resource, physical-input and consumer qualification in separate WIP records.
- Bind qualified paired verdicts to every scheduled role's raw provenance and enforce the fixed whole-frame allocation budgets on all retained rounds.
- Activate shown modal Menu test owners before opening popups so prior deactivation or hosted warning focus cannot make later fixtures close their initial popup.
- Stabilize Menu foreground fixtures by activating the modal-loop owner, keeping the cursor target visible, and retrying a Grid UIA event only when another application steals focus; report the foreground or covering window when the tests still cannot run.
- Prepare the verified GitHub-hosted ARM64 desktop when first-sign-in WWAHost and UserOOBE windows cover foreground tests, and reassert the warning's topmost patch position. Do not capture stale keyboard focus from a minimized foreground window; retain exact hit-test refusal and restoration of the recorded desktop state. Establish a visible foreground owner before the Menu sent-cancellation fixture opens its modal popup.
- Record completed S0-S2 intrinsic sizing and stable forms in Done, with deferred S3-S7 proposals and unfinished performance, platform and consumer qualification in separate WIP plans.
- Reset the native IME undo fixture's text and undo history before each admitted foreground attempt, preserving
  the same editor and its original composition notifications, two-undo sequence and late-result checks.
  A forced first-loss regression also verifies that a third undo cannot expose a discarded setup edit.
  Bounded per-attempt diagnostics retain the setup observations. The activation helper services sent messages
  with the existing 800 ms polling deadline; sent callbacks remain subject to the test watchdog. Foreground
  authorization and retry limits stay unchanged. Test guidance and the validation contract describe the setup.
  This fixture/helper repair changes no control rendering, gallery tiles or design-system previews.
- Retain canceled, failed and successful native focus attempts separately, and add bounded activation/focus/session
  setup observations to the zero-size NativeTextInput fixture. Reset success per attempt and preserve its assertions,
  activation order, timeouts and foreground-loss policy. Documentation, specification and design-system/gallery
  review found no visible product change; published pixels remain applicable.
  Record four complete ASan foreground-suite passes with zero skips, exact before/after provenance and verified
  desktop restoration. Preserve the earlier cancellations separately; Release/Debug foreground qualification and
  original failure attribution remain open.
- Fix Linux performance tooling fixtures to resolve evaluated native inputs on the host filesystem and identify test-owned helper processes by their exact native creation instance, retaining owned-path rejection, timeout, descendant-survival and bounded-drain checks.
- Add explicitly approved automatic Start for foreground tests with `test.ps1 -Interactive -InteractiveAutoStart`: a visible 30-second countdown defaults to Start unless cancelled, retaining desktop refusal, warning and verified restoration. Native receipts distinguish automatic and clicked starts, preserve the actual policy/countdown and reject mismatched automatic metadata; ordinary manual confirmation keeps its Cancel default.
- Marshal embedded form label relationship notifications across COM apartments, preserving bounded coalescing and prepared-source retirement when clients retain event values.

  Real-client regressions distinguish duplicate valid payloads from intermediate values, gate the pending batch
  explicitly and drain admitted callbacks during teardown. Provider creation failure for a current label drops the
  relationship event with a diagnostic; native retired-label history still supports genuine clear notifications.
  Missing form notifications retain bounded client arrivals and owner publication attempts. Shared UIA test waits
  wake for COM messages while preserving the cached sender and three-second notification deadline. Delivery failures
  invoke the existing diagnostic path with the property ID/HRESULT; its per-thread sink is not delivery or retry evidence.

  The input/accessibility contract and hosting guide describe the transport. Reviewed gallery tiles and design-system
  previews remain current: this internal notification change affects no layout, drawing, control state or public API.
- Preserve finite native CI qualification windows after source-bound ARM64 cold-build/provenance timeouts: Full remains
  25 minutes on x64 and receives 45 on ARM64; all six enclosing budgets include the unchanged 15-minute consumer
  qualifications and setup/artifact allowance. Retain the failed runs and regression checks without relaxing native
  watchdogs, correctness, sanitizer, resource, provenance or performance acceptance.
- Bound the ARM64 ASan native CI job at 60 minutes while retaining all stage watchdogs and eight consumer qualifications; add workflow budget regression coverage and preserve the source-bound historical cancellation evidence.
- Verify paired-study harness copies and original backup bytes before execution and restoration, fail closed on corruption, and retain failed attempts. Run verified hosted foreground suites through the restoring desktop lease with a foreground-owning parent and a child-specific grant; keep local confirmation and all failure and skip gates.
- Fail UIA test-client quiescence timeouts and retain bounded client/provider event timelines for Grid selection diagnostics while preserving semantic event assertions.
  Validate the retained UIA child/timeline inventory and late or in-flight callback observations with fifteen bounded source-only replay cases; preserve the original intermittent failure and its unproven cause.
- Reconcile prepared Tree rows and interaction-only preparation with current reentrancy/selection guards; deliver embedded control-property events through bounded marshalled batches, preserve event-sender runtime IDs without retaining row snapshots, and add real-client held/reentrant delivery, fallback, retirement and focus/selection coverage. Consumer prepared-row activation remains separately qualified.
- Bind benchmark build reuse to compiled source, installed dependencies, the resolved toolchain and actual artifacts;
  verify unchanged source, executable, fixture, tools, environment and power policy around each measured run, and retain
  invalid samples separately instead of stamping a stale or concurrently changed executable as current evidence.
  Version the attestation to retain each side's expanded projects and resolved source inventory while comparing stable
  compiler, shader-role, linker and librarian profiles. Require a fresh build for old receipts and refuse unsupported
  heterogeneous compiler options, generators, build events or tool overrides rather than publishing incomplete provenance.
  Bind the actual solution configuration and build mappings; default-output builds use incremental compilation only when
  the prior v2 receipt verifies every input, tool and final artifact and a separate receipt binds every intermediate
  profile path and byte; otherwise rebuild. Keep final-only SkipBuild independent of disposable cache. Hash actual
  resolved C++/HLSL bytes and all owned native include inputs per side, and all selected MSVC/ATL/SDK/WinRT/VS/NETFX
  tool inputs, including extensionless headers and optional-root absence. Refuse unsupported external/ignored inputs,
  response/path overrides and foreign intermediate headers. Allow only each project's canonical MSBuild failed-build
  status marker so a failed compile can retry with guarded Rebuild; it never authorizes stale reuse or foreign headers.
  Consumer output roots retain their existing build behavior.
- Preserve explicit local interactive-test refusal in every CI environment, including fully identified hosted runners. Exercise both marker sets before any build or child work; hosted foreground jobs retain their separate guarded lease mode.
- Add opt-in intrinsic control measurement and FlexPanel flow with shaped Unicode metrics, explicit wrapping and fallback sizes, stable editor widths, bounded numeric caches, overflow reporting, RTL geometry, and shared native/embedded preparation guarded against reentrant callbacks.
  - Preserve callback-authored replacement options, retire staged arrangements after nested measurement, and validate represented fractional/extreme-coordinate bounds before child geometry is committed.
- Match the paired benchmark's allocation to its exact randomization test by independently drawing each block's ABBA/BAAB order. Version the study and judge, bind the assignment generator to policy approval, verify protocol and seeded schedule replay, reject historical globally balanced studies for qualification, and correct the retained accessibility study's statistical interpretation while preserving its measured tradeoff and original records.
- Recover refused warning activation on verified GitHub-hosted Windows test desktops with a guarded click on an owned,
  temporarily clipped opaque warning patch; reject held buttons and foreign/uncertain capture, retain refused-target
  diagnostics, and verify click release and restored window shape/style/layered attributes before granting a child the foreground.
  Ordinary local confirmation and failed/skipped-suite checks remain mandatory.
- Retain and independently replay the repaired v2 same-binary A/A calibration: 144 guarded reports and 72 controls.
  Both judges have zero aggregate regression flags, but every control remains unstable and all timing/memory cells
  drift. Preserve the original reports, unchanged thresholds and unresolved Grid flags; keep seed-policy and required-CI
  qualification open and record a bounded initialization/backend/scheduler attribution pilot as the next investigation.
- Integrate virtual Grid automation and first full-frame presentation with the current lazy accessibility publication, model binding guards and canonical provider identities; preserve the queried model assignment during concurrent row and cell creation. Retain the unfinished prepared-tree work and independent performance-policy qualification.
- Opt-in FormPanel/FormField composition with stable editors, shared/wrapped labels, descriptions, textual validation and semantic-editor UI Automation relationships. Existing manual layout remains explicit; application values, validation and Apply/Cancel stay in consumers.
  - Library layout/accessibility tests, control guide and design-system guidance/previews. Consumer pin changes and physical IME/touch/native ARM64 qualification remain separate gates in the indexed plan.
  - Native and embedded property/text publication stops after a notification destroys, detaches or hides its semantic editor or replaces the attached root. Actions on an unavailable retained editor return UIA_E_ELEMENTNOTAVAILABLE and preserve its draft; providers and snapshots do not keep controls alive.
- Retain S0-S2 intrinsic/Flex/form validation across all six builds and all 57 x64 noninteractive suite/log pairs,
  plus twelve successful Debug/Release/ASan foreground suite/log pairs, exact desktop restoration, candidate-only
  Manual/Form diagnostics and bounded Grid heap/retention runs. Preserve first failures and confirmation timeouts,
  including ASan's third attempt with no child, failed restoration and a subsequent unavailable-input-desktop
  check. The fourth locally confirmed ASan run completes the local x64 focus gate; native ARM64, physical-input,
  consumer and paired-policy acceptance remain separately open.
- Establish actual desktop foreground ownership in authorized menu/text fixtures by reusing the lease backend's scoped input attachment when a direct activation request is refused. Explicitly activate context-menu owners before opening their popups, keep noninteractive activation blocked, and preserve failure reporting and production deactivation behavior.
- Preserve callback-owned focus, capture and cross-host ownership during child/tab extraction; stop an older removal
  when cleanup moves its owner or restores interaction in the requested branch.
- Derive foreground-run restoration summaries from the recorded desktop statuses, preserve missing/failed restoration diagnostics, and avoid attributing pointer movement to a fixture from the restoration report alone.
- Keep relocated exact-pin consumer qualification running after a native suite failure in all six CI profiles,
  including both ASan annotation variants, while respecting cancellation and preserving failed native/aggregate results.
- Add a separate, bounded ComplexUi startup/CPU/cache/heap diagnostic and guarded runner with exact native receipts and checked batch-driver imports, without changing benchmark acceptance metrics or policy qualification requirements.
- 2026-10-10: Preserve per-frame complex-UI timing samples and distinguish QPC counter ticks from the C++ clock's nominal period; reject overflowing aggregates and invalid counter frequencies, validate complete diagnostics against the unchanged FPS/percentiles and retain historical receipt compatibility without changing acceptance thresholds or qualifying the proposed policy.
- Bind migrated benchmark qualification to all three required scenarios, full v2 build identity, all 26 declared metrics and the complete consumed judge decision. Replay both attested judges and every scheduled same-side control from the hashed raw receipt bytes, then consume the canonical control drift without rereading comparison files; reject fabricated or partial evidence while preserving historical and local diagnostic report readability.
- Stage native TSF document activation and revalidate control/session identity around callback-capable operations; detach old state before teardown callbacks so a reentrant replacement session remains active. Bind production text stores to a per-session dispatch cookie, reconcile edits made during synchronous TSF callbacks on one posted turn, preserve a newer thread-manager focus document during cleanup, and prevent process-exit pop callbacks from restoring editor focus or cache state.
- Suppress TSF sink text and selection notifications for the store's own ACP edits, defer callback-observed external document changes until the active lock unwinds, and retire native posted work with its TSF session cookie.
- 2026-10-09: Preserve a different TSF document's focus while restoring a retired native editor's HWND association,
  including failed staged activation. Revalidate the host transition and resulting document before restoring focus,
  so a newer callback-selected document survives. Diagnose foreign-document setup separately from retirement.
- Scoped-testing fixtures restore both environment-variable presence and value, including originally absent and present-empty values, so running tooling cannot alter later native receipt identities.
- Scoped build and native run evidence now hashes installed platform vcpkg triplet files plus status, package inventory and ABI metadata; missing dependency inputs prevent receipt reuse.
- 2026-10-09: Use native temporary paths in performance identity fixtures on Windows and Linux. Derive the
  immutable base judge's version from its actual source, allowing both legacy and versioned bases while retaining
  source-hash, receipt-byte and version-mismatch rejection checks. Correct the native edit-message fallback fixture
  to use an edit message and verify HWND caption routing through application/default handlers with and without
  logical editor focus. Preserve ARM64 foreground failures and add popup, activation and read-only hosted-desktop
  diagnostics to identify their cause without weakening focus guards or approving skips.
- Git preserves original bytes in the retained production-review packet and hashed scheduling/qualification records, so checkout line-ending conversion cannot invalidate their recorded SHA-256 identities.
- Make the versioned DxUi design system and committed harness gallery the documented publication surface, removing the private artifact dependency from current guidance.
- 2026-10-09: Isolate desktop-refusal tooling fixtures from concurrently written repository logs while checking that the refused run leaves existing log and receipt bytes unchanged.
- Performance identity now hashes MSBuild's validated expanded project and all imported content/order under the same Configuration, Platform and output-root globals as the build. Baseline refresh separately verifies platform, toolchain, dependency and environment identities before overlay; only full identity remains eligible for benchmark receipts.
- Persistent full-value inspections inherit text flow, mirror placement in RTL, and consume the complete outside-dismissal gesture without activating underlying controls.
- Bind paired benchmark qualification to the normalized judge hash and version approved by an immutable base policy;
  reject candidate judge replacement even when its reported decisions agree. Record the actual WARP DLL hash alongside
  its version in migrated receipt identity. Keep the proposed policy unqualified until independent calibration and
  explicit policy review are complete; historical results remain readable without becoming migrated qualification.
- A/A paired calibration now builds one worktree once and measures that exact executable under both randomized role labels, preserving distinct per-run receipts without relying on path-independent binaries.
- 2026-10-09: Dispatch each posted Unicode mnemonic before inspecting the same-thread popup state, verify duplicate
  matches do not invoke commands, and assert the selected closing command. Correct the IMM application-replacement
  fixture to verify insertion at its preserved caret rather than assume SetText moves the caret to the end. Verify
  RTL submenu visible-surface anchoring and left preference independently of overlapping native shadow bounds.
- 2026-10-09: Preserve the newer native text-input session activated synchronously by HWND focus transfer, and verify plain-menu accessibility record publication after the provider is requested.
- Harden native attachment and accessibility dispatch: reject competing or repeated attachments that would
  leave stale owners, require exact HWND/message/type when taking bounded payloads, and propagate failed menu
  posts through a compatible HRESULT accessible-invoke callback. Exhaustion and retry, provider retirement,
  callback failure, and rejected reattachment have registered regression coverage.
- Native text input cancels previews when editors become read-only or masked and when their host hides or suspends
  at zero size. Late IME messages cannot restart an inactive HWND or steal focus. Cancellation preserves newer
  application text, blocked replacement messages reject their pointer before reading it, and sequential completed
  TSF compositions retain separate undo units.
- Publish native accessibility state lazily and coalesce mutation batches while keeping owner queries fresh and focus
  transitions synchronous. Bind snapshot-derived peers to the inspected control identity, release action locks before
  callbacks, and reject delayed visual-line operations when concurrent endpoint or document edits invalidate their input.
  Preserve current text in retained native ranges and prevent stale attachment messages from publishing into a new host.
- Abort unpublished accessibility snapshots when reentrant Tree or Grid model getters retire their control or change
  its model, including navigation, hit geometry and focused-item lookup. Revalidate action-side model reads and
  resolve disabled Tree/Grid child actions through their actual owner. Retired Grid records report unavailable.
  Share a private borrowed-model guard across Tree, Grid and accessibility; a mutation revision rejects pointer
  restoration and same-model reentrant notifications as well as physical retirement and model replacement.
  Reacquire parent child storage across paint, tick and hit-test callbacks; restore page/scroll paint state and reject
  retired host hits or partial root-replacement frames. Keep failed collections out of selection commits, preserve
  both selection buffers on failed growth, and contain standard exceptions at native dispatch and geometry boundaries.
  Distinguish completed notified checkbox/expansion edits from replaced model bindings so lifetime checks preserve
  successful UI Automation actions while rejecting retired requests. Empty Grid painting emits metrics without a
  borrowed-model callback during cleanup.
  Propagate model changes into host geometry invalidation so a partially painted embedded frame cannot publish
  new row hit geometry against incomplete pixels. Re-resolve stable row/column identities after a selection delegate
  notifies a reorder in the same binding.
  Defer page bounds installed during paint until the next preparation, including outgoing transition pages, and
  reject partial page-replacement frames. Check the accessibility rebuild budget at its lazy first-query boundary.
  Reuse the guarded parent traversal for StackPanel layout without allocating a snapshot, and preserve a nested
  completed layout after child bounds callbacks retire the tree or change its layout inputs.
  Reject partial native frames after supported child clearing, extraction, reparenting, visibility or enabled-state
  changes under an unchanged root, and schedule corrective painting for attachment changes. Include delegate
  replacement in host geometry invalidation for Tree and Grid. Preserve the single-select UIA Add rejection while
  testing child selection replacement through Select.
  Invalidate flow/density and Tree/Grid metric changes, and capture host geometry in borrowed queries. Recheck input
  after hover and hit callbacks so the current click cannot reach a newly mirrored cell before repaint. Dispatch each
  captured embedded event once, preserving draft continuation after sibling layout. Keep color-only dirty input
  available outside paint, and reject an in-paint palette replacement.
  Bound shared UI Automation test-client provider requests while retaining the existing startup deadline and event assertions.
- 2026-10-09: Start the unrelated owner-timer regression's safety deadline after popup discovery and report timer
  and dismissal state on failure, while retaining the required timer-id-1 dispatch assertion. Re-enter TSF activation
  after deliberately retiring the fixture's document instead of only synchronizing its existing native cache.
  Make submenu setup nonactivating and diagnose activation failures without unrelated window names. Let a posted
  mnemonic complete before success cleanup, retaining bounded failure cleanup and the exact command assertion.
- Honor disabled native focus transfer for editors, including idempotent logical focus changes; keep OS text services
  bound to the actual focused HWND. Track embedded preview ownership so hide, zero-size and focus cancellation restore
  the entry text while preserving newer application text. Add focus regressions and reconcile nonactivating fixtures.
- 2026-10-09: Preserve another window's keyboard focus when resetting an inactive editor cache or replacing its root.
  Remove the unused native text-session focus-restoration option and cover both transitions under the desktop lease.
- 2026-10-09: Retire native IMM previews immediately after application text replacement and reject late payloads
  until a fresh composition starts. Keep text and composition chosen by reentrant result callbacks, including
  focus transfer, and preserve the committed result when its callback changes editors. Honor no-GCS composition
  cancellation while preserving earlier undo history and rejecting late payloads.
  Cancellation rechecks editor lifetime and session ownership after virtual state reads and contains standard
  exceptions without erasing a successor.
  The eligibility-transition regression explicitly acquires HWND keyboard focus and starts its IMM transaction
  before checking preview cancellation, matching the native host's input prerequisites.
- Add an opt-in hosted A/A calibration dispatch that measures one explicit revision with the same binary under both labels, retains diagnostic reports, and never gates pull-request qualification.
- Report Grid replacement focus after group collapse, copy selected rows in visible order, and resolve stable row and
  column identities after selection callbacks before inspecting or activating a double-clicked cell.
- 2026-10-09: Preserve callback-selected logical focus across superseded outer requests and TSF context retirement.
  Contain standard exceptions from focus/reset callbacks, acknowledge failed transitions safely, and retire old-tree
  focus before releasing its owner. Cover loss, gain, host notification, target retirement and the real TSF parent setter.
- 2026-10-09: Immediately retire the native editor session, TSF document and cached text when a host focus
  notification removes its target, including a throwing callback. A returned live child loses acknowledged focus.
  Cover destruction and ownership transfer before any message pump can repair stale state.
- 2026-10-09: Refuse reentrant native host attachment during teardown, preserving balanced HWND and shared-resource reservations while permitting a later attachment after detach completes.
- Route the TSF composition fixture through native character dispatch, verify deferred focus announcements after their client events, hold foreground focus throughout the removal observation, exercise all 50 described history rows, and exclude unrelated application names from focus-test diagnostics.
- 2026-10-09: Stage application text-service activation and retire old resources before client or TSF callbacks.
  Preserve a callback-installed successor and foreign TSF focus, reject stale deferred store generations, and
  refuse reentrant attachment during Detach while allowing explicit reattachment after teardown completes.
- Advance the consumer API to revision 4 with ownership-safe child/tab extraction, separate Grid/Tree focus callbacks
  and selection membership, quoted Unicode TSV and persistent full-value inspection. Harden native text composition
  undo and password input, Unicode menu mnemonics, described-menu fallback and high-contrast behavior; account for
  explicit CI, interactive and platform qualification without reusing skipped evidence.
- Propagate disabled ancestor state to retained accessibility properties and reject UIA actions, focus and text-range
  selection before consumer callbacks. Native text-service eligibility shares the host interaction rule; enabling
  the ancestor permits retry on the same live controls. Preserve the test runner's reporting functions during
  capability-skip parsing.
- Native WindowHost renders and presents a full frame after creating or resizing a flip-model swap chain, even when the first invalidation is partial. The x64 Debug, Release and ASan Debug runs each passed all 19 requested noninteractive suites, including the Rendering regression; NewControls recorded 10 existing capability skips per profile. All three ARM64 configurations cross-build. Retained Release paired comparisons did not confirm the initial timing finding; native ARM64 runtime and consumer capture qualification remain pending.
- Repair callback and focus lifetime faults in Grid, Tree, editors, Panel, PageHost, tabs and UI Automation, including root promotion across reset callbacks and overlay owner retirement and self-replacing callable/notification argument lifetime, mutable callback-state persistence and captured-resource cleanup ordering; release the accessibility snapshot mutex before application actions; bound provider creation with token transport; preserve Grid range endpoints, reversed native edit selections and PageHost inheritance; drain async menus safely at process exit, dispatch unrelated timers and correct popup cancellation/scroll state; coalesce deferred TSF locks without nested-loop reposting; guard failed solid-brush creation; correct inactive-selection and Tree focus contrast and clipped Tree/Grid offscreen metadata; publish native range values, limits and steps and embedded row focus; terminate text-range movement at its boundary; preserve embedded double clicks and pointer device identity; distinguish scoped-test skips and pending work from reusable qualification.
- DxUi Grid controls expose UIA GridPattern counts and on-demand `GetItem` for offscreen rows, backed by a bounded snapshot cache retaining the 16 most recently materialized offscreen rows.
- Keep PrePush obligations local for uncommitted inputs or a candidate that changes during GitHub coverage discovery.
- Add optional immutable prepared Tree accessibility rows with complete offscreen Unicode names and bounded snapshot capture; existing models retain their fallback behavior.
  - Coalesce native structure notifications on one reusable delivery slot so a real UIA callback can invoke an owner action without blocking publication. Canonical roots no longer retain superseded creation snapshots.
- Embedded structure notifications use a bounded coalesced delivery slot and a COM-marshalled provider
  proxy on an MTA. Public embedded providers retain their STA/site contract. A held UIA client callback no longer
  runs inline on the publishing owner or retains historical prepared row snapshots. Disconnect revokes registration
  and clears pending delivery without joining clients. API revision 3 and the public C++ interface are unchanged.

  Library completion is recorded in `Specs/Plans/Done/PreparedTreeAccessibility_2026-10-06.md`; continuing performance,
  foreground and consumer qualification stays in `Specs/Plans/WIP/ProductionReview_2026-10-05.md` and its consumer
  handoff register. Actual consumer callbacks and current paired acceptance remain required before adoption closes.

  - Recorded the x64 Debug/Release/real ASan test matrix and three ARM64 cross-builds for the pushed structure-delivery source, including independent readback of 1,394 archived files. Current-source paired scenes and RedPrism client qualification remain open.
- Internal embedded UI Automation property-event providers preserve control identity without retaining complete
  creation snapshots, so event references kept by UIA do not pin superseded prepared Tree row epochs. Public
  retained row providers and text ranges preserve their existing source ownership and stale-control guards.
- Add an explicit embedded interaction layout boundary for caller-arranged bounds between frames, preserving deferred painting, capture cancellation and full preparation after failure, size/DPI or device changes.
- Name active native test sources by scope and scenario, select affected tests by default, reuse exact successful local evidence, and account for matching PR coverage while keeping full/native/foreground qualification explicit.
- Add an indexed WIP plan from an adversarially verified production review of the 25 September - 4 October merges
  (#21-#65), revalidated after #66 and #67 and extended to their scoped-testing tooling: use-after-free paths, keyboard,
  accessibility, text-input, tooling, scoped-testing and CI defects with fixes and failing tests, simplification
  proposals and the developer's open questions, with every finding's evidence in an appendix.
- Slider takes the thumb of the 9 September touch review and adds touch feedback. Its accent thumb is visible at rest:
  14 DIP (20 hovered, 16 pressed) in a 24 DIP gray disc, where it was 6, 16 and 12 DIP in a 20 DIP disc. While a touch
  contact drags the slider, a 48 DIP touch halo, the accent at 24% (an opaque 2 DIP ring in high contrast), grows from
  the disc to the grab area around the finger that covers the thumb and shrinks away after the release. A cancelled drag
  removes it at once, and the mouse and pen never show it. The hit band and the grab radius are unchanged.
  - **Pointer device.** `ControlHost::GetPointerDevice` reports the device of the pointer event being handled
    (`PointerDevice::Mouse`, `Touch` or `Pen`). A window host reads it from each mouse message's extra information, which
    Windows marks for the touch and pen contacts it promotes (`PointerDeviceFromMessageExtraInfo`); an embedded host
    takes the new `PointerEvent::device`, the mouse when an application names none, so existing initializers are
    unchanged. API revision stays 3: these are additions.
  - **Tests.** Animation: the halo's growth, settling at 48 DIP, release, cancellation and seek, a mouse drag without it,
    and reduced motion snapping it. WindowHost: the classification of the extra information, and a touch-marked message
    that drags a slider. Embedded: `PointerEvent::device` reaching the host and the slider. The geometry checks of
    Animation and NewControls follow the new thumb.
  - **Gallery and design system.** A new `Slider / Touch pressed` tile, and every sheet regenerated. The Slider
    guideline, preview and tokens follow, and the published design system is republished with them.
  - Specified in `UI_ControlsAndLayout.md` and `UI_InputAndAccessibility.md`, with `docs/controls.md` and
    `docs/hosting.md`.
- `TestMenuChoosesTheCursorWhenItOpensAndCloses` no longer fails when another application takes the foreground while
  it runs. Its menu activates its popup, and a takeover dismisses the menu as designed: under AddressSanitizer the
  desktop application hosting a developer's session took the foreground back before the test had read the popup
  ("read the menu popup rectangle", twice on 4 October). The test now plays its attempts through
  `RunUntilForegroundHeld` with windows of its own, records its first failed expectation and lets the attempt whose
  owner kept the foreground decide, so a regression still fails; a takeover in every attempt records a capability skip
  that names the application. Every attempt puts the physical cursor back, where a failure used to end the process
  with the pointer moved, and an attempt whose expectation failed prints `[MENU CURSOR]` with how often its owner lost
  the foreground and which process holds it.
  - **Evidence.** A takeover simulated after the menu appears (`SimulateForegroundTheftForTest` on the popup and the
    owner) fails the test as it was, with the same message. With the change, a takeover in the first attempt repeats it
    and passes, one in every attempt records the skip, and a menu that closes itself with nobody taking the foreground
    still fails at once.
  - Specified in `Testing_Validation.md`.
- Interactive validation preserves desktop lease progress without mixing it into its structured result, with
  regression coverage for passing and failing children. Focus-event test clients use the modern UIA client with
  bounded provider requests and retain their existing setup and notification deadlines; menu subscription and
  native test-window failures now report the failing stage or Win32 error. Library behavior and gallery pixels
  are unchanged.
- Add an indexed WIP proposal for intrinsic sizing and forms, variable-height lists, overlay lifetime and focus,
  read-only Markdown help, and reusable motion/theme authoring, grounded in RedSalamander, RedXe and RedPrism with
  proposed APIs, staged validation, paired resource evidence and separate consumer adoption gates.
- The validation workflow runs once per change. A push to a branch other than main starts nothing, since its pull
  request validates the same code on its merge ref: in the four days to 4 October, 43 of 73 commits ran every job twice,
  and 45 of 71 push runs were on such branches. A pull request whose every changed path is documentation (Markdown,
  `Specs`, `Changes`, `Measurements`, `docs`, `.agents`, `LICENSE` and the formatting and gallery workflows) skips the
  six native jobs, about 130 runner minutes; 5 of the last 40 pull requests were such. Pushes to main and manual runs
  still run every native job, because consumers adopt the main commit whose latest push run succeeded, and so does a pull
  request whose scope cannot be read. The formatting workflow checks pushes to main alone too.
  - **Tools.** The new `native-scope` job runs `Tools/Get-NativeScope.ps1` (rules in `Tools/NativeScope.psm1`) on the
    pull request's commits and paths from `BenchmarkGate.psm1`. `Tools/tests/Test-NativeScope.ps1` covers the rules,
    every tracked file, the step on fixture merge commits and the workflows' wiring.
  - Specified in `Testing_Validation.md`, with `Tools/README.md` and `CONTRIBUTING.md`. No native job, suite, consumer
    build or benchmark changed what it runs.
- Tree and Grid stop using themselves when the accessibility publish that follows a selection destroys them: UI
  Automation event delivery dispatches messages, and a message may rebuild the controls before the publish returns.
  `Tree::SelectVisibleIndex` and `Grid::SelectRow` (private) now report a control that did not survive its publish as
  well as its delegate, so a tree's press, expander, double click, context menu, arrow keys and type-ahead, and a grid's
  press, double click and arrow keys, no longer expand, arm a drag, capture the mouse, invoke, activate a row or
  invalidate for a destroyed control. Ctrl+A in both, a tree's multi-select change and a grid's keyboard group collapse
  stop after their publish too, and `Tree::NotifyDataChanged` no longer calls `OnTreeSelectionSetChanged` for a tree its
  publish destroyed. `Tree::RequestSelectVisibleItem`, `RequestAddVisibleItemToSelection` and
  `RequestRemoveVisibleItemFromSelection` return false for a tree that did not survive them, so UI Automation reports
  the element gone.
  - **Grid selection delegate.** A grid no longer touches itself after `OnGridSelectionChanged` destroyed it during a
    group collapse (the Left key or a press on the group's header), `NotifyDataChanged`, `SetModel`, `SetSelectionMode`
    or a checkbox toggle whose model change moved the selection. `NotifyDataChanged`, `SetModel` and `SetSelectionMode`
    read the destroyed grid when they published after the delegate, and so did the key's group collapse.
  - **Tests.** With a client listening, the Accessibility suite replaces the window's root at the first selection event
    each publish path raises (`UiaTest::SelectionEventInterruption`), for a tree and a grid that fill their window and
    beside a button. In the Grid suite, `TestGridGroupCollapseSelectionDelegateReplacementStopsTheInput` and
    `TestGridSelectionDelegateReplacementDuringModelChangesStopsTheGrid` have the selection delegate replace the controls.
    Against main's library they fail (AddressSanitizer, or their result, capture or invalidation check), except the
    release of a click on a multi-selection, which main already stopped; each of the fourteen guards removed on its own
    fails a named test.
  - Specified in `UI_InputAndAccessibility.md`, with `Testing_Validation.md`, `docs/controls.md` and the request and
    helper comments of `DxUi.h`. No signature or visual changes.
- Home and End in a scrolling menu now show the menu's top and bottom padding with the first and last rows, as the menu
  shows them when it opens; they used to leave 4 DIP of padding scrolled out of view. A header or separator before the
  first navigable row or after the last comes into view too, when it fits with the row (`EnsureItemVisible` in
  `DxUi.Menu.cpp`).
  - **Tests.** `TestContextMenuPopupScrollsOversizedContent` (NewControls, nonactivating) now requires End to scroll to the
    full extent and Home back to zero. Against the library before this change it fails at End.
  - Specified in `UI_InputAndAccessibility.md`. API revision stays 3. The gallery shows menus as they open, so it is
    unchanged.
- A Tree's selection that becomes one new item while a previously selected item leaves the tree (removed, or hidden by a
  collapsed ancestor) now raises `ElementSelected` on the new item, as a Grid already did for a row out of view, instead of
  one `Selection_Invalidated` of the tree: the new item's event says that the others left the selection, so the item that has
  no element needs no event of its own. A change that leaves no such item, or that does not end in one new item, is
  reported as before. One condition of `CollectSelectionChanges` (`DxUi.Accessibility.cpp`) no longer treats trees apart.
  - **Tests.** The Accessibility suite's single-selection tree step that removes the selected item while the application
    selects another now hears `ElementSelected` and `IsSelected` of the new item; the multi-select tree's new step (two selected
    items, one leaving the tree as the application selects a third) hears the third selected and the other's `IsSelected`
    change. Both failed against the library before this change, which raised the tree's invalidation.
  - Specified in `UI_InputAndAccessibility.md` (Selection events) and `Testing_Validation.md`; `docs/controls.md` and the
    Tree plan follow. API revision stays 3. Nothing visual changed.
- A Tree with a single selection and a Grid raise UI Automation's selection events, as a multi-select Tree already did, so a
  screen reader hears a list's selection move whatever kind of list it is (the developer's decision of 2 October).
  - **What a client hears.** Every change of a tree's or a grid's selection, from a click, a key, a UI Automation request or
    the application's setters (silent to the delegate, not to clients), raises the SelectionItem `IsSelected` property change of
    each item or row whose state changed; `ElementSelected` on the one that became the whole selection; otherwise
    `ElementAddedToSelection` and `ElementRemovedFromSelection` on each that joined or left; and, past 20 changes, one
    `Selection_Invalidated` on the control instead (the multi-select tree's threshold). An item that left the selection and
    has no element is also an invalidation: a tree's item that left its rows, a grid's row out of view (a grid's rows are
    virtualized: a snapshot holds those on screen and the selected ones) or removed from the model, except that a row out of
    view needs no event when one row became the whole selection, since that row's `ElementSelected` says the others left.
    The events come from the item's own element and the invalidation from the control's, which is the window's when a
    collapsed root stands for the control; window hosts raise them after the focus announcement of the publish, embedded
    hosts from `UpdateAccessibility`. A multi-select tree raises what it did, and turning its multi-select off now removes
    the items it drops.
  - **How** (`DxUi.Accessibility.cpp`). The diff a publish made of multi-select trees (`CollectSelectionChanges`, was
    `CollectTreeSelectionChanges`) compares the selected ids of every tree and grid: the set, a single selection's one item, a
    grid's selected rows. It stays in publishing and grows no per-publish work: an unchanged selection costs a comparison of
    its ids and no allocation; sizes that differ by more than 20 are an invalidation before an id is compared; otherwise only
    the ids between the two selections' common start and end are compared (scanned up to 16, else one sorted copy a side),
    and collecting stops at the 21st change. It no longer builds hash sets of both selections and of every row of the tree.
    `RaiseSelectionEvents` (was `RaiseTreeSelectionEvents`) raises a tree's items and a grid's rows from their own providers.
    Something can run while it raises (an outgoing call of UI Automation's in a single-threaded apartment dispatches
    messages): it now ends once the host is disconnected or an embedded view's root is gone, as before, and also once the
    control is hidden, removed or replaced, so no event reaches an element that is gone. An embedded host's selection diff is
    made by the publish, as a window host's is.
  - **Tests.** The Accessibility suite drives each change through the window's own messages (no foreground), UI Automation's
    path or the setters, and requires the in-process client to hear exactly the expected selection events of each step, for
    a control that fills its window and for its twin beside a button: a single-selection tree's click, Up, setters, clearing,
    and items leaving the tree; a grid's click, Down, Ctrl+click, Shift+click, clearing, Ctrl+A, exactly 20 and 21 changes,
    rows out of view and a selected row leaving the model (the #51 tests that raised these events themselves now hear the
    library's). The multi-select tree's test now hears turning multi-select off and stays silent for 30 selected rows that
    moved. A diagnostics hook, `DebugSetAccessibilitySelectionEventHookForTest`, stands for what runs while events are raised:
    hiding the grid, replacing the window's root or detaching the host from it ends the raising after that event. The
    Embedded suite hears a view's single-selection tree and grid events (click, keys, setters, Ctrl and Shift clicks,
    clearing, Ctrl+A) and ends the raising when the view is hidden or its root replaced. Every one of these tests failed
    against the library before this change, and each of sixteen single-point mutants of it fails a named step (among them:
    grids or single selections left out of the diff, no `ElementSelected`, grid rows raised as tree items, the threshold at
    20, the common end of the two selections not trimmed, a row out of view named, the lookup of a large selection left
    unsorted, and each check that ends the raising).
  - Specified in `UI_InputAndAccessibility.md` (a Selection events section), `UI_ControlsAndLayout.md` and
    `Testing_Validation.md`; `docs/controls.md`, `docs/hosting.md` and the Tree plan follow. API revision stays 3 (no public
    declaration changed; the hook is an internal diagnostics function). Nothing visual changed, so the gallery and the design
    system are unchanged.
- Every row of a menu without descriptions is now a UI Automation element, as a described menu's rows already were, so
  a screen reader can read, focus and invoke the rows of any native menu (RedSalamander's destination-menu test found
  none in an ordinary menu). Ported from `codex/menu-description-layout` (`15be545`, `d45c361`): three conditions on a
  popup's descriptions are gone from `DxUi.Menu.cpp`. Commands are MenuItem elements with Invoke, radio and toggle rows
  report their checked state, information rows are text and separators stay out of the tree. A row the viewport scrolled
  away reports `IsOffscreen` with no rectangle until UIA focus scrolls it into view (`DxUi.Accessibility.cpp`), and the
  native focus a popup receives selects no row in any menu: it restores only a row the keyboard or UI Automation chose.
  - **Snapshot sizing.** A window host's accessibility snapshot now counts its records first, reserves its vectors once
    and makes each record in place (`65b0257` of the same branch, rebuilt on main), which helps every host and a long
    menu most: a Down at 4,096 rows takes 24% less (7.9 to 6.0 ms) and holds 0.97 MB less.
  - **Cost.** Six interleaved runs per side against main (x64 Release, `Measurements/PlainMenuUia/2026-10-02`): an open
    menu holds about 1.6 KB more live heap per command row and 1.9 to 2.0 KB per radio row (+19,967 bytes for twelve
    commands, +6.39 MB for 4,096), all returned on close. A key or wheel notch that moves the rows takes about 0.3 ms
    plus 1.4 to 2.6 µs per row more: Down takes 340 µs instead of 38 for twelve rows, 635 instead of 38 for 128 and
    6.1 ms instead of 38 µs for 4,096, where opening takes 77 ms instead of 60. Described menus are unchanged. The
    developer accepted this cost on 2 October 2026; `Core_PerformanceAndResources.md` records the envelope.
  - **Tests.** `TestPlainMenuAccessibilityInvokesAndDisconnects`, `TestPlainMenuAccessibilityScrollsFocusedRow` and
    `TestMenuNativeFocusSelectsNoRowAndRestoresTheChosenOne` join the described-menu group, which runs in the Menu and
    the nonactivating NewControls lanes.
  - Specified in `UI_InputAndAccessibility.md`; `docs/controls.md`, `Testing_Validation.md` and the `accessibleName`
    comment in `DxUi.h` follow. No API changes, and nothing visual changed.
- A window-host element can no longer act on a control that replaced its own, in the cases a review of the unmerged
  `codex/fileops-ui-qualified` branch found still open (its fix, rebuilt on main's element identity):
  - **The window's element.** While a single semantic control collapses into the window's element, that element is the
    control's element and is bound to it as every other element is to its control. Once the control is replaced or stops
    being the only one, a retained window element and an action already queued from it report `UIA_E_ELEMENTNOTAVAILABLE`
    instead of invoking the replacement (a queued `Invoke` from another thread ran the replacement's action), while its
    focus and point queries still answer that nothing is there (an embedded view's replaced root still reports every call
    gone); the window gives a newly acquiring client a fresh element.
    A window element acquired while no control collapsed into it is gone in the same way once one does.
  - **Focus callbacks that rebuild the controls.** An element's `SetFocus` and `Invoke` whose focus-changed callback
    rebuilds the controls report the element gone instead of success, and leave the callback's own focus choice;
    `Button::Invoke` with `focusSelf` no longer touches the button that callback destroyed.
  - **Runtime ids.** An element whose control is gone answers `GetRuntimeId` with `UIA_E_ELEMENTNOTAVAILABLE`, as every
    other call.
  - **Tests.** The branch's five native-lifetime tests, ported to the Accessibility suite, and a sixth for a window element
    acquired before its control collapsed into it. All but the queued text-range `Select`, which main already refused,
    failed before this change; each of the nine single-point reversions of the fix fails one of them.
  - Specified in `UI_InputAndAccessibility.md` and `Testing_Validation.md`; the plan is `CodexBranchReview_2026-10-02`.
- A multiline `TextField` draws its caret only inside its text viewport: a caret on a partly visible line was drawn past the
  viewport's edge, over whatever lies below the field. The caret's line is clipped to the viewport (`19ca44d` of the
  `codex/multiline-caret-viewport` branch). The Embedded suite's `TestMultilineCaretViewport`, from that branch, renders the
  caret on a WARP surface at 96, 144 and 192 DPI, editable and read-only, and requires no caret pixel outside the viewport;
  it failed before this change (20 caret pixels below a partly visible bottom line at 96 DPI). Specified in
  `UI_ControlsAndLayout.md`; `docs/controls.md` follows.
- A described native menu row holds one text layout instead of two (plan `MenuDescriptionMemory_2026-09-27`, the
  row-layout item). Its label, an empty spacer paragraph and its description are paragraphs of one DirectWrite layout
  built from the body format.
  - **Layout.** The description's range takes the small format's font (family, size, weight, style, stretch and locale,
    read back from the formats and applied where they differ, and the small format's tab stop for the layout, since only
    the description can hold a tab). The spacer's font size is set per row and width until its line is exactly
    `ceil(label height) - label height + 3` DIP tall, so the description starts 3 DIP below the label's height rounded up
    to whole DIPs, where a layout of its own was drawn. The heights and line counts are sums of the layout's line
    heights, which are bit-identical to what two layouts reported, and a row seeds the next row's spacer with the size it
    settled on, so rows whose labels are as tall are laid out once.
  - **Drawing.** One call draws the row: the label in its color and the description through a drawing effect on its
    range, which is one brush per popup and Direct2D device, recolored for each row just before its draw and recreated
    with the device.
  - **Memory.** A layout holds about 17 KB of shaping storage plus about 30 bytes a character, so the saving is per
    layout, and the popup-local sharing this replaces saved only where labels repeat. Whole-menu live heap, Release x64,
    `MenuResourceScaling` v5, open minus before, median of the last 16 of 32 cycles (the same in three runs of each
    build): rows with distinct labels 596,882 to 395,910 bytes for twelve rows (-33.7%), 1,096,836 to 695,752 for 24
    (-36.6%) and 2,100,287 to 1,298,940 for 48 (-38.2%); rows that all repeat one label, which main shared one layout
    for, 388,728 to 394,952 (+1.6%), 660,862 to 692,886 (+4.8%) and 1,208,673 to 1,292,258 (+6.9%). The developer
    accepted that cost for repeated labels on 2 October 2026 (the row-layout packet's option 1: real menus have distinct
    labels). A label has to repeat in about seven rows of one popup before sharing beats a layout per row, and a plain
    menu holds 16 bytes more (two pointers). In isolation (`MenuTextLayoutResources` v2, twelve rows) the native layouts
    hold 453,754 live bytes as pairs and 253,762 as one formatted layout per row.
  - **Pixels.** The 420 captures of a five-theme, eight-fixture, four-DPI matrix with keyboard, hover, wheel and scrolled
    states (emoji, Hebrew, Arabic, CJK, Thai, stacked marks, tabs, line breaks, an empty label, a long token) are
    byte-identical to main's in pixels and geometry, and so are all six gallery sheets, so `docs/gallery` needs no update.
  - **Tests.** `MenuResourceScaling` v5 adds the distinct-label menus (the earlier cases repeat one label in every row)
    and `MenuTextLayoutResources` v2 the one-layout mode. Six Menu-suite tests hold the row to the two-field contract
    against a separate layout measured in the test (heights, line counts, widths and the gap, through DPI changes), to
    its colors (enabled, disabled and hovered rows, and color glyphs), its tab stops, the layout count, the host's two
    formats agreeing on every property a layout holds for all its text, and the description surviving a lost device; ten
    mutants each fail a test, and the count test fails on main's two layouts.
  - **API.** `DebugSimulateContextMenuPopupDeviceLoss` and `ContextMenuPopupItemLayoutDebugState::descriptionOffsetDip`
    are additive diagnostics, so the API revision does not change; `rowLayouts` now counts one per described row.
- A control that focuses itself from an input handler no longer touches itself once the focus callbacks destroyed it
  (the control that lost the focus, its own focus handler and the host's focus-changed callback run inside
  `SetFocusControl`, and an application may rebuild the controls from any of them). The internal
  `FocusControlAndSurvive` gives a control the host's focus, first the window's when asked, and says whether the control
  outlived it. All 28 places where a library control focused itself now go through it, and the 25 that went on using
  the control stop when it is false: the presses, double clicks, context menus and mnemonics of Button, Toggle,
  RadioButton, PageIndicator, Slider, ColorSwatch, MenuBar, TabControl, ComboBox, Splitter, ColorPicker, TextField, Grid
  and Tree, a TabControl's tab keys, and removing the tab that held the focus. `Button::Invoke` uses it too. `TabControl::SelectTab` (private) now says whether the control
  outlived its focus and selection callbacks, so a tab press no longer captures the mouse for a destroyed control.
  UI Automation's Select and AddToSelection, and the focus of a grid row or cell (which selects it), now check that
  their grid or tree survived the selection's delegate before focusing it, and report `UIA_E_ELEMENTNOTAVAILABLE` where
  they focused a destroyed control before. `Grid::SelectRow` (private), which they share with a grid's press, double
  click and arrow keys, went on refreshing the destroyed grid after its delegate: it now stops and says so, and its
  callers stop too, as `Grid::RequestRemoveRowSelection` (RemoveFromSelection) and Ctrl+A now do. A tree's selection
  already stopped after its delegate. `docs/controls.md` says which callbacks may rebuild the controls, and which of
  Grid's delegate calls should post a rebuild instead.
  - **Tests.** `RequireFocusReplacementLeavesControlAlone` (`DxUiTestHelpers.h`) runs each of those handlers with a
    focus-changed callback that replaces every control, in the Control, EditorControls, ComboBox, TextField, Grid and
    Tree suites. `TestNativeAccessibilitySelectionDelegateReplacementStopsTheFocus` does the same with a grid's and a
    tree's selection delegate for UI Automation's actions, and `TestGridSelectionDelegateReplacementStopsTheInput` with
    a grid's for a click, Down and Ctrl+A. AddressSanitizer catches a handler that touched its destroyed control; each
    test fails so against main's library.
  - Specified in `UI_InputAndAccessibility.md`; `Testing_Validation.md` and the codex review plan follow. No API
    changes, and nothing visual changed.
- The described-menu memory plan moves to Done. Its waiver left the performance contract on 30 September, after paired
  sets within the bands, and one layout per described row merged as #37, after its pull request's hosted paired set found
  no regressed metric. CI's native ARM64 Debug, Release and ASan Debug jobs now run the Grid multiline-cell verification
  suites (workflow run 36951713344, no capability skip), so the Grid text plan, the test contract and the plan index no
  longer list that run as remaining.
- `vcpkg-install.ps1` restores with the Visual Studio installation and default MSVC toolset that MSBuild compiles DxUi
  with, not the newest toolset vcpkg finds. The development machine's VS 18 Insiders has MSVC 14.52.36725, which has no
  x64-hosted ARM64 compiler, beside the default 14.51.36231, so every fresh ARM64 restore failed configuring
  `wil:arm64-windows` (vcpkg chose
  `14.52.36725\bin\Hostx64\x64\cl.exe` for it and the compile test ended in `LNK1104` on `MSVCRTD.lib`), and a consumer's
  compiled vcpkg libraries could be built by a newer toolset than the one that links them.
  - The installation comes from the discovery `build.ps1` uses, now one function (`Get-DxUiVisualStudioInstallation` in
    `Tools/VisualStudio.psm1`, which `test-consumer.ps1` and `Test-AsanRuntime.ps1` call too), and the toolset from that
    installation's `VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt`; nothing is hard-coded. A missing or
    malformed version file fails before anything is cloned, naming the file and the repair.
  - Each platform gets an overlay triplet, `<output root>\vcpkg-triplets\<platform>\<triplet>.cmake`
    (`Tools/VcpkgTriplet.psm1`): the pinned vcpkg checkout's triplet copied unchanged in its own line endings, then
    `VCPKG_VISUAL_STUDIO_PATH` and `VCPKG_PLATFORM_TOOLSET_VERSION` (major.minor), passed to `vcpkg install` as
    `--overlay-triplets`. It is rewritten only when its bytes change, so a patch update of the default toolset leaves it
    alone. vcpkg's package ABI hash changes with the triplet, so the first restore after this change rebuilds the
    packages (WIL here, built in 5-6 s). In an ARM64 restore on an x64 host the host triplet's tool ports keep the stock
    triplet; they run during the restore and are not linked.
  - A fresh ARM64 restore and a fresh x64 restore now succeed with vcpkg's own `Compiler found:` line naming
    `14.51.36231\bin\Hostx64\arm64\cl.exe` and `...\Hostx64\x64\cl.exe`. The interface (`-Platform`, `-OutputRoot`) is
    unchanged, so a consumer that runs the pinned checkout's script (RedXe, RedPrism and RedSalamander do) needs no
    change, and the script still parses in Windows PowerShell 5.1, which RedSalamander runs it with. A consumer's own
    installer for compiled libraries needs the same pins. `Tools/tests/Test-VcpkgTriplet.ps1` covers the fixture
    installations, the overlay text, the write-only-on-change rule and the wiring; each of 26 throwaway mutants (dropping
    either pin, losing the stock text, always rewriting, a second discovery, a new installer parameter, and more) fails it
    (`Build_ToolchainAndConsumption`). A nonvisual tooling change: no gallery image or design-system preview changes.
- A `Tree` row that straddles the viewport's top or bottom edge no longer paints past the tree's frame. Before, rows
  were culled only when wholly outside the viewport, so a straddling row was drawn whole. A selected row half scrolled
  away by a thumb drag painted its fill up to a row height over the frame and the controls above, and a reorder marker
  on such a row escaped the same way. Rows, including those an expansion animates, are now clipped to the viewport, and
  the marker to 1 DIP past it, so an insertion line on the edge keeps its width. Wholly visible rows are unchanged.
  The gallery's Tree / Hierarchy tile, whose viewport cuts its last row, loses one pixel row of that row's badge edge
  that used to paint into the frame's inset. `TestTreeRowsStraddlingTheViewportEdgesPaintOnlyInsideIt` fails without
  either clip.
- `Tree` selects several items (plan `TreeReorder_2026-09-21`). `Tree::SetMultiSelectEnabled(true)` is opt-in and off by
  default: a tree that never enables it keeps its single selection, its modifier-blind clicks and keys, its pixels and
  its callbacks, and every existing Tree, Accessibility and Control test passes untouched. On, the selection is a set held
  in `GridSelectionModel` (Grid's class, so its anchor and gestures): click selects one row and is the anchor, Ctrl+click
  toggles, Shift+click selects the visible range from the anchor (across group boundaries), Shift with Up, Down, Home,
  End, Page Up or Page Down extends it, Ctrl with those keys moves the focus alone, Ctrl+Space toggles the focused
  row (plain Space still invokes it, and the space character of Ctrl+Space is not typeahead) and Ctrl+A selects every
  visible row; Left and Right expand or collapse the focused group without touching the selection, and where they move
  to the parent or the first row of a group they follow the same Shift and Ctrl rules; a right-click on a selected row
  keeps the selection, an expander click leaves it alone, and a double-click with Ctrl or Shift only activates. The focused item (`GetSelectedItemId`, new `GetFocusedItemId`, what the focus ring
  and the keys use) and the set (new `GetSelectedItemIds` in visible order, `IsItemSelected`) are distinct; the new
  setters `SetSelectedItemIds` and `SetFocusedItemId` are silent like `SetSelectedItemId`. `ITreeDelegate` gains
  `OnTreeSelectionSetChanged(std::span<const uint64_t>)` (default no-op): once per change of the set, after
  `OnTreeSelectionChanged` of the same gesture, never for an unchanged selection (a click on the one selected row, Ctrl+A
  on a full selection, rows that only moved), with the tree's state already final so a delegate may read, change or
  destroy the tree. `NotifyDataChanged` and `SetModel` keep the selected ids that are still visible rows, in the
  model's order, and report the rest as one change; a collapse that hides selected rows deselects them, as it did a
  single selection. Every selected row paints with `selectionFill`/`selectionText` (`selectionInactiveFill` while
  unfocused) and only the focused row draws the focus ring, selected or not (`TreeDebugRowVisualState::current`).
  Drag-reorder keeps its single source: a press with Ctrl or Shift never drags, a plain press on a row of a multi-selection
  keeps the selection while the pointer is down so the delegate can move `GetSelectedItemIds` when the dragged row
  belongs to it, and a click that never became a drag collapses to that row on release (Escape and capture loss leave
  the selection alone). UI Automation: the Selection pattern reports `CanSelectMultiple` and lists every selected item,
  each item reports `IsSelected`, only the focused item reports `HasKeyboardFocus`, `Select`/`AddToSelection`/
  `RemoveFromSelection` change the set through the same callbacks (`AddToSelection` adds and never toggles, and
  `SetFocus` moves the focus without selecting), and a publish that changes the selection raises `ElementSelected` (one new item),
  per-item `ElementAddedToSelection`/`ElementRemovedFromSelection` with the `IsSelected` property change, or one
  `Selection_Invalidated` (over 20 items, or a selected item left the tree), for window hosts and embedded hosts; a tree
  without multi-select reports and raises what it always did. Fourteen Tree, two Accessibility and one Embedded test
  cover it, and the gallery gains a `Tree / Multi-select` tile. The API revision does not change (additive: `Tree::SetMultiSelectEnabled`,
  `MultiSelectEnabled`, `GetSelectedItemIds`, `IsItemSelected`, `SetSelectedItemIds`, `SetFocusedItemId`,
  `GetFocusedItemId`, `RequestAddVisibleItemToSelection`, `RequestRemoveVisibleItemFromSelection`, `OnSelectAll`,
  `ITreeDelegate::OnTreeSelectionSetChanged` and the diagnostics field `TreeDebugRowVisualState::current`; private
  members changed). Known limit, unchanged: in a window whose only semantic control is the tree, UI Automation does not
  deliver events raised on its items (their parent chain ends at the tree).
- The Tooltip suite's timer fixtures no longer depend on wall-clock timing.
  - **The failure.** `TestTooltipLayerHideDelayExpiresAfterTimerTicks` scheduled the default 100 ms hide, pumped messages
    for 50 ms of wall time, and required the tooltip to be visible. A CI runner that stalled overran that margin and failed
    the check, on a pull request that did not touch tooltips.
  - **The cause.** The deadline is on the animation dispatcher's clock.
    - While the dispatcher is idle, that clock reads the wall clock, and its first tick restarts it from the wall clock. A
      stall between scheduling and that first tick therefore put the clock past the deadline at once. A 150 ms stall
      injected there reproduces the CI failure.
    - Once the dispatcher is running, each tick moves the clock by the time since the previous tick, clamped to 50 ms.
  - **What the hide-delay fixtures do now.** They keep the dispatcher ticking with a subscription of their own, take the
    deadline from its clock, and dispatch one message at a time. Each tick is therefore observed with the state it left.
  - **Hide delay.** With a delay of twice the clamp, at least one tick lands before the deadline. The tooltip must be visible
    after each such tick, and hidden after the first tick at or past the deadline.
  - **Pointer move.** The move-cancels-hide fixture moves the tooltip one tick into the delay, then requires it to stay
    visible once the clock passes the old deadline. Before, a stalled runner let it pass without testing the cancel.
  - **Passive tooltip lifetime.** The old check never tested the five-second display lifetime: with the old check in place, a
    6 s lifetime still passed.
    - It ran after a click that had already hidden the tooltip: mouse-up releases capture, and losing capture clears the
      tooltip.
    - Its window was never shown, and a host ticks its tooltip only while its window is visible, so the tick did nothing.
    - Even on a visible tooltip, its tick at `GetTickCount64()` plus 6 s mixed the wall clock with the dispatcher's. On a
      machine whose mouse hover time is about a second or longer, that tick lands before the lifetime ends.
  - **What the passive fixture does now.** It shows its window without activating it, and checks the lifetime before the
    click. The tooltip is shown with a tick past the longest show delay (2.5 s), and the lifetime is checked exactly from
    that tick: visible at 4,999 ms, hidden at 5,000 ms. The rest of the fixture is unchanged, apart from a message that now
    says the click hid the tooltip, not the lifetime.
  - **No new hang risk.** A ten-second limit ends a run whose ticks never come. Library behavior is unchanged.
- Grid selection membership no longer scans a large selection, and a selection model no longer keeps the room of one it has
  dropped. `GridSelectionModel::IsSelected` was a linear search of the ordered ids and a `Grid` asks it once for every visible
  row on every paint, so after Ctrl+A on a long list each repaint searched the selection 24 times (0.9 to 1.4 us a call at
  20,000 selected rows, 47 to 94 us at 1,000,000); a pending Tree multi-select change reuses the model. The model now keeps
  its ids twice, in selection order (what `GetOrderedSelection` returns) and ascending beside it, and answers a selection of
  up to 1,024 ids by the scan it always used and a larger one by a binary search of the ascending copy, which allocates
  nothing. What a selection holds is unchanged: the order of `GetOrderedSelection`, the anchor rules of `Toggle` (the first id
  of the selection order when the anchor leaves), `SetRange` (the id it started from) and `PreserveOrdered` (the first id
  kept), an id a list gives twice (held twice), and the exception contract (`Clear`, `SetSingle`, `Toggle` and the accessors
  stay `noexcept`; `SetRange` and `PreserveOrdered` leave the selection as it was when an allocation fails).
  - The limit is 1,024, not the 16 to 64 that a first measurement suggested. That measurement asked the same 32 ids on every
    pass, so a processor learned which way each comparison of a search went and the search looked 2 to 5 ns at any size; its
    0.7 to 2 ns slowdown below 64 ids belonged to the two executables (built alike, the sorted copy is never slower than `main`
    in that order). The ids of the rows on screen, asked of a selection of hashed ids, come in no order a processor can learn,
    and a search then costs 5 to 20 ns more than the scan at 8 to 128 selected ids (a miss at 16 ids: 4.4 ns on `main`, 18.6 on
    the sorted copy alone). The two meet at about 500 to 650 ids; 1,024 is the first power of two beyond them, so that no size
    is slower than the scan it replaced. In three builds of ten runs per side (`main`, the sorted copy alone and this; x64
    Release, WARP; run as A, B, C, C, B, A), of 82 per-call comparisons at up to 1,024 ids against `main` 80 are within noise
    and 2 read slower at the 5% rate, and all 16 above 1,024 ids are faster (1,500 ids: -90% in the order a processor
    predicts, -44% to -59% in random order; 1,000,000 ids: -100%, 14 to 16 ns, or 149 ns in random order, against 49 to 94 us).
  - A Grid's paint no longer grows with its selection: Prepare takes 22% less at 200,000 selected rows and 64% less at
    1,000,000 (27% to 30% and 70% to 73% in the first set), flat at 0.5 to 0.9 ms, and what `IsSelected` costs inside a paint,
    isolated by painting alike with a small and a full selection, falls from 0.05, 0.35 and 1.6 ms at 20,000, 200,000 and
    1,000,000 rows to nothing measurable; a paint allocates as often as before, and no paint metric differs from the sorted
    copy alone.
  - A buffer with room for more than 4,096 ids (32 KiB) is given back when the ids that replace its contents need at most half
    of it: `Clear` and `SetSingle` swap it with an empty vector (no allocation in a Release build, so both stay `noexcept`),
    `SetRange` makes both copies beside the old ones and swaps them in, a `PreserveOrdered` that drops ids keeps no room it
    reserved for a selection that shrank, and `Toggle` leaves its room. After Ctrl+A over 200,000 ids a model held 3.2 MB (twice
    what the ordered ids alone held); it holds 0 bytes after `Clear`, 16 after a click on a row and 1,600 after a Shift+click 99
    rows away, and a selection of 4,096 ids keeps its room. Giving the room back costs 0.1 to 0.2 ms and getting it again
    0.3 ms at 200,000 ids (1 to 2 us at 20,000), against 0.4 to 11 ms for the Ctrl+A itself.
  - `PreserveOrdered`, which `NotifyDataChanged` calls on every data change of a Grid with a selection, asks about every row of
    the model. The sorted copy made it cheaper than the hash set it replaced when all or half of the rows are selected (0.70 ms
    instead of 1.45 for 20,000 ascending ids, 8.2 instead of 41.9 for 200,000), but dearer for a modest selection in a long list
    with hashed ids: 200,000 rows with 16 to 5,000 ids clicked took 2.4 to 11 ms where `main` took 1.2 to 2.8. It now asks a
    table of bits (16 to 32 per selected id) first and searches only the rows it lets through: 0.2 to 1.1 ms for 3 to 5,000
    ids, with 2 or 3 heap calls where `main` made 5 to 5,008 and the sorted copy alone 1 or 2.
  - The costs: 8 bytes per selected row (the model grows from 40 to 64 bytes); `SetRange` over ids that do not already ascend
    sorts the second copy (1.0 ms for 20,000 ids, 10.9 ms for 200,000; a probe puts a radix sort at about a seventh of that,
    and it is not done); `Toggle` at 1,000 scattered ids takes 0.26 us where it took 0.17; and an empty selection costs the
    scan's 4.7 ns a call where the sorted copy alone cost 2.2.
  - Tests (Grid suite): a copy of the old linear logic as the reference, and fixed-seed randomized runs over universes of 1
    to 5,200 ids (so that selections pass 1,024 and 4,096 ids) that check count, order, anchor and `IsSelected` after every
    operation and the room rule after every mutator that replaces the selection, and must reach repeated ids, fallbacks, dropped
    ids, unchanged data changes, the anchor's removal, selections on both sides of both limits, and every way of giving room
    back; focused cases (a selection grown past 1,024 ids and shrunk back, answering membership at every size around the
    limit; `Clear` keeping 4,096 ids' room and giving back 4,097's; a range over exactly half of the room giving it back and
    one id more reusing it; a click and a Shift+click after Ctrl+A at the Grid; a long list of 60,000 hashed rows kept in two
    orders; the earlier ones for repeated ids, anchors and orders); and `static_assert`s of the `noexcept` contract. The room is
    asserted through an additive diagnostics accessor, `GridSelectionModel::DebugGetBuffers`, the library's own exact count,
    like `DebugGetContextMenuResources`. Of 40 throwaway mutants, 35 are caught (the first campaign's 15, now also through
    `Toggle` and the large selections, where the scan hides the ascending copy; the scan dropping the newest or oldest id; the
    search reading the wrong copy; each limit and half-rule comparison; releasing one buffer but not the other, for `Clear`,
    `SetSingle` and `SetRange`; the filter turned off or built from the wrong ids), and the other 5 cannot fail a test because
    they give the same answers (a scan limit of 1,023 or 0 ids, the scan and the search swapped, a filter that lets every id
    through, `SetRange` testing the room of one copy only, the two always being equal): the per-call measurement sees those.
  - The opt-in `DxUi.EmbeddedTests.exe --benchmark-grid-selection <report.json> [parts]` (`Tests/Embedded/GridSelectionBenchmark.h`,
    fixture `dxui-grid-selection-v2`) measures paint, the isolated cost, `IsSelected` per call in both orders, the heap a model
    holds after each way back from Ctrl+A, the mutators and `PreserveOrdered` over a long list with synthetic data; the
    allocation hook of `EmbeddedTests.cpp` keeps an exact live byte count on request. Its receipts and README are under
    `Measurements/GridSelection/2026-10-01` (two sets of the sorted copy against `main`, and the three-build set).
    API revision stays 2 (an additive diagnostics accessor, and private members of `GridSelectionModel` and so the size of
    `Grid`, changed). The performance contract, the testing contract and `docs/performance.md` describe the budget and the
    measurement; no default or pixel changed (the six sheets of a local Release render are byte-identical to `main`'s and to
    `docs/gallery`).
- DxUi's private window messages are registered by name instead of being `WM_APP` offsets, so an application's own
  messages on the window it shares with DxUi can no longer collide with them: RedSalamander's test message at
  `WM_APP + 0x6A` was DxUi's accessibility action. All sixteen (`src/Support/WindowMessages.h`) now come from
  `RegisterWindowMessageW` as `RedSalamanders.DxUi.<Component>.<Purpose>.v1`, with values in 0xC000–0xFFFF that no
  application message can take: the five that reach the application's window (the accessibility action and provider
  creation, the process-exit detach, the end of a focus gain's turn and a modal menu's menu-bar hover), the ten that
  menu popups receive, and `TextInputServices`' deferred lock, which was registered already and takes the new name.
  Each is registered once, on first use, and every sender and receiver compares that cached value. A failed
  registration is 0 (`WM_NULL`): no sender posts or sends it, each one behaving as when its post fails, and no
  receiver matches it, since a registered message does not compare with a message value and only `Matches` recognizes
  one. `TextInputServices::Attach` reports such a failure as `E_FAIL` rather than a stale `GetLastError`, which could
  read as `S_OK`. A window procedure forwards every message, registered ones included, to `HandleMessage`; DxUi
  reserves no `WM_APP` value, so consumers can drop their reservations of `WM_APP + 0x6A` to `0x6D` and `0x539`. An
  application that drove a modal menu's menu-bar hover by posting `WM_APP + 0x539` itself, as RedSalamander's main
  menu does, calls the new `ContextMenu::PostMenuBarHover` instead. The WindowHost suite checks that every message is
  registered, distinct and never `WM_NULL`, and sends and posts application messages at each former value to show that
  they reach the window procedure while `HandleMessage` neither consumes nor acts on them; the Menu suite shows the
  same for `WM_APP + 0x539` during a modal menu. API revision stays 2 (additive `ContextMenu::PostMenuBarHover`).
  Nothing visual changed, so the gallery is unchanged.
- A failed runtime check in a Debug test run no longer opens a dialog on the desktop.
  - The STL range check a mutant tripped opened the CRT's modal Abort/Retry/Ignore box. Such a box holds an unattended run
    until its watchdog ends it, and interrupts whoever is at the desktop.
  - Every native test executable now first calls `Tests/Support/FailureReports.h`. The report goes to stderr and the run
    ends with exit code 3, without Windows Error Reporting's dialog. The Embedded executable calls it before `main`, so
    the fingerprinted `BenchmarkMain.h` is unchanged.
  - `Test-TestWatchdog.ps1` runs the hidden `--failure-report-self-test` and requires it to end within its bound with
    exit code 3 and the report (`Testing_Validation`).
- A menu test probe of a popup on another thread now waits a bounded time and never touches the popup from the caller's thread.
  - **The failure.** On CI, `TestMenuPopupMaterialsProduceDistinctCaptures` hung until the 300 s watchdog (x64 ASan Debug,
    PR #42; the rerun passed).
    - Every step of its driver is bounded except the capture probe, a cross-thread `SendMessageW` with no timeout.
    - A thread that is still pumping messages answers such a call at once, so the popup thread itself had stopped,
      most likely inside the capture's render. Nothing recorded where.
  - **The fix.**
    - The item rectangle, paint, text and layout probes, the backdrop installer and the bitmap capture now use the state
      probe's design: the popup thread answers into a shared dispatch, and the caller waits at most 3 seconds (the state
      probe stays posted and bounded at 1 second).
    - A popup thread that does not answer fails the probe instead of holding the driver, and with it the open menu.
  - **Why not just add a timeout.** These probes passed pointers into the caller's stack. With a plain
    `SendMessageTimeoutW`, a late answer would have written into a dead frame.
    - Now the payload is registered (`SendMessagePayload` in `PostedPayload.h`). A late answer lands in the shared
      dispatch, and a payload that is never taken is freed with its window.
  - **Two cross-thread reads removed.**
    - The capture and backdrop probes read the popup from the caller's thread before checking threads.
    - The item layout probe had no cross-thread path at all, though the Menu suite's drivers call it.
    - All of them now read the popup only on its own thread. The layout probe has its own registered message,
      `RedSalamanders.DxUi.MenuPopup.DebugGetItemLayout.v1`.
  - **Tests and diagnostics.**
    - `TestContextMenuDebugCaptureBoundsWedgedWindowThread` wedges the popup thread for 4 seconds and requires a capture
      sent meanwhile to fail at its bound (2.9 to 3.9 s), then a capture to succeed once the thread runs.
    - The capture readiness wait prints its longest probe when it times out.
    - The cause of the CI hang itself is not established; a recurrence now names it.
- The Menu suite's modal-loop peek test no longer races its own driver thread.
  - **The failure.** `TestMenuModalLoopPeeksOnlyLivePopupsWhenAPeekClosesASubmenu` failed once on CI's ARM64 Release runner,
    on a pull request that does not touch menus: "the modal loop goes on peeking after a peek closed the submenu". Its
    driver had passed every step, yet the test kept no peek after the close.
  - **The cause.** The test's hook closes the submenu from the loop's peek of the root popup's state probes, and the submenu
    is destroyed before the hook sets the event the driver waits on. The driver then found the submenu gone at once and
    posted its next state probe while the pass that fired the hook still had the root's probe peek to finish. That peek
    could remove the probe: the root answered it and the driver ended the recording before the loop's next pass peeked
    anything.
  - **What the test does now.** After the hook fires, the driver posts only a wake and waits for the first peek kept after the
    close before it posts another state probe. That also makes true what the test assumes: no state probe is pending when
    the hook closes the submenu, so the rest of that pass goes on through the chain the close changed.
  - **Still a test of the loop.** The wait changes only when the driver posts its probes. A chain walk that kept a copy
    taken before the first peek (the shape #42 fixed) would still peek the closed submenu's window on the pass that fired
    the hook, and the test still fails on any kept peek of a window that is gone.
  - Library behavior is unchanged.
- The native menu's modal loop no longer reads a freed popup when its chain changes during a peek.
  - `PeekMessageW` first runs the handlers of messages other threads sent to the menu's thread, and such a handler can
    close or open a submenu. The loops that drain the popups' own paints and state probes walked `controller.popups` with
    a range-for, so a submenu closed during a peek left the loop reading past the shortened chain.
  - An x64 ASan Debug Menu run on main failed once in four with a container-overflow in `PeekMenuDebugStateMessage`.
  - One helper, `PeekMenuPopupMessage`, now indexes the chain afresh for every peek and holds no popup across the call,
    without allocating. The priority order is unchanged: input, then the popups' paints, then the probes.
  - `TestMenuModalLoopPeeksOnlyLivePopupsWhenAPeekClosesASubmenu` closes the open submenu from the loop's peek of the
    root popup's probes, through the new diagnostics hook `DebugSetContextMenuModalLoopPeekHookForTest`. It requires the
    loop to peek only live popups afterwards. It fails on the previous loop, and an index loop that caches the chain's
    size fails it with an STL range check.
- `test.ps1 -Interactive` runs the control suites that need the person's real desktop under a desktop lease of DxUi's own, with a
  warning before it takes anything and the foreground window, keyboard focus and pointer put back afterwards. More than twenty
  control tests (22 in the Menu suite, a few in NativeTextInput) record a capability skip in a run that cannot get focus, and the
  last run of them went through an ad-hoc wrapper rebuilt from a RedSalamander header recovered from an old commit. Nothing about
  the library changed: this is the test harness.
  - Selection: without `-Suites` the run is `Menu` and `NativeTextInput`; `MenuResources` and `MenuResourceScaling`, which also
    reject `--no-activate`, run when named. Any other suite is refused by name before anything is built. The list is
    `Tools/InteractiveRun.psm1`'s, and `Test-InteractiveMode.ps1` keeps it equal to `DxUi.ControlTests.exe`'s own `suiteCanActivate`.
    A run without `-Interactive` is unchanged, including for these four suites, and never reaches the lease.
  - Refusal: before anything is built in a CI job or a process with no interactive window station; after the build the lease checks
    the session natively (`DxUi.InteractiveLease.exe --check`: visible window station, not session 0, active session, an input
    desktop it can open and that is its own, no screen saver, a readable pointer) and checks again when it is about to ask, so a
    locked screen or a disconnected session refuses with its reason. Nothing is shown or taken by a check.
  - The warning is a dialog (`Tests/InteractiveLease`) that says what will happen and for about how long. Its default button is
    Cancel, so a key pressed by accident as it appears cannot start a takeover, and if nobody answers within two minutes the answer
    is Cancel (exit code 21, nothing taken). During the run a banner at the top of the primary monitor, above every window and
    click-through, tells the person to keep hands off the keyboard and mouse.
  - The lease records the foreground window, its keyboard focus and the physical pointer before the dialog appears, takes a
    session-wide lease (a second run refuses instead of queueing), keeps the system awake, runs each suite as a child of its own in
    a kill-on-close job (the foreground is granted to that child alone; only a process the lease started is ever ended) and
    restores the foreground, then the focus, then the pointer, verifying each by reading the desktop and never by a call's result.
    It does so on every exit path: passing suites, a failing suite, the watchdog's exit code 124, a hung child, a child that cannot
    start, a cancelled or unanswered dialog, a warning that cannot be shown, Ctrl+C. The pointer is restored last because activating
    a window can move it. A pointer the fixtures did not put back is reported with where the run left it, and never counted as the
    fixtures' own restoration.
  - An interactive run passes only when every suite exits 0, none records a capability skip (it exists to run what other runs
    skip) and no part of the desktop failed to come back. Logs and receipts take the suffix `.interactive` and a receipt records
    the lease, so they never replace those of the run that records the suite's skips.
  - Tests, none of which takes or asks for a desktop: the new `InteractiveLease` control suite (36 tests, in every `test.ps1` run,
    `--no-activate`) restores a desktop built of fake windows, a fake pointer and a fake foreground and runs the whole lease against
    fake services on every path, requiring the restoration and the release of the lease and the display each time; 28 throwaway
    mutants of the restoration and the orchestration (restoring in the wrong order, trusting a call that reports success, skipping the
    restoration after Cancel or a failed child, never releasing the lease, a timeout taken for a Start, and the rest) each fail it.
    `DxUi.InteractiveLease.exe --self-test` proves the Windows services on a private desktop that is never the input desktop:
    children with their logs, exit codes, bound and stop, the session's lease, and the dialog (Start, Cancel, no answer, a stopped
    run) and the warning. `Test-InteractiveMode.ps1` covers the selection, the refusals (two bounded runs of `test.ps1` under a CI
    environment end before anything is built), the plan and result files and that `test.ps1` reaches the lease only through
    `-Interactive`; 19 throwaway mutants of the PowerShell side and the dialog's source each fail one of the two scripts.
  - Hardening before review:
    - **Failed checks:** the lease routes its own failed checks away from dialogs, as every test process does.
    - **`<cwchar>`:** `Tests/Support/FailureReports.h` now includes `<cwchar>` for `std::fputws`. The lease was the first file
      to include it before anything else, and Debug failed to compile.
    - **Ending a test process:** the two tooling tests that end a test process that outlived its bound now end only that
      process, through their own handle, never its process tree.
    - **Snapshot comparison:** the refusal tests compare their before and after file listings in ordinal order; `Sort-Object`
      is not a total order for those paths, and a Release run failed the comparison on identical listings.
    - **Refusal text:** the refusal tests read the child's output without its color codes. On CI's Ubuntu runner the child colors
      its error text although its output is redirected, and the codes split the reason the test looks for.
  - Docs: the contract is in `Testing_Validation` (Interactive tests), the command in `docs/performance.md` and `Tools/README.md`,
    and `AGENTS.md` and the build and input skills say to run it only with the person's agreement. A nonvisual tooling change: no
    gallery image or design-system preview changes.
- The paired benchmark runs on GitHub for every pull request to `main` that changes something it measures, so a merge waits
  on a hosted runner and not on a quiet developer machine, where the same-binary controls drifted and the set proved
  nothing. The job's first step matches the pull request's changed paths against `Get-BenchmarkScopeRules`: the library
  inputs and harness every receipt hashes (`src`, `include`, `Build`, the build props and vcpkg manifests,
  `performance.ps1` and its comparator and benchmark inputs), the sources of the benchmark executable
  (`Tests/Embedded`, `Tests/Support`) and the fixtures and samples compiled into it, the build and restore scripts, the
  paired measurement and gate tooling and `ci.yml`; Markdown never counts. The steps after it run only when one matched,
  so a pull request that changes none of them ends the job within a couple of minutes, passed, and a step that cannot
  decide fails the job instead of passing a pull request unmeasured. The job always starts rather than being skipped,
  because GitHub reports a skipped job under its unevaluated name expression, which a required check of that name would
  never see.
  - The `paired-benchmark` job compares the pull request's merge ref with that merge commit's first parent, the base as
    the merge ref was made, so the two differ by exactly this pull request (the merge base with the branch would also hold
    what `main` gained since the branch was cut), in the gating scenarios `Default`, `MultilineGrid` and
    `MultilineGridDistinct`, three repetitions each: six runs per side, whose smallest attainable p is 0.0022. A run
    takes 10 to 15 minutes (a pull request's job is bounded at 45, a manual run's at the 90 it always had), a newer push
    to the pull request cancels the older run, the token stays `contents: read`, and the pinned actions are the ones the
    other jobs use. A pull request's check is named `paired-benchmark (pull request)`, apart from the push and manual
    runs of the same job, so that a required check names exactly one check run.
  - The job summary lists each scenario's set verdict and every metric's medians, change, p-value, band, same-binary
    controls and outcome, flagged metrics first; `paired-benchmark-x64-Release` keeps every receipt, comparison,
    `summary.json` and the conclusion as `verdict.json`. The check fails for a confirmed degradation, a regressed metric
    whose own same-binary controls stayed within its band (an exact budget: stayed equal), and for an inconclusive run, a
    regressed metric whose controls drifted beyond it. GitHub has no neutral job conclusion and a green check would read
    as a pass, so both fail; an inconclusive run is re-run, and a flagged metric is listed whatever the conclusion.
    Nothing is rebaselined: the gate measures the base afresh. A run with no regressed metric passes as no regression
    established, and its summary counts the metrics whose controls could not hold their band.
  - The controls of the flagged metric decide, not those of all twenty-six, because a hosted runner drifts beyond some
    band in nearly every control: in the retained A/A set (`Measurements/HostedPairedGate/2026-10-01`, the same library
    code built twice) all 18 controls drifted, in 1 to 13 of 26 metrics, mostly p95 timings (frame, preparation and
    composition), while the eight exact budgets never drifted and nothing was flagged in 78 metric tests. A second
    hosted A/A run (`aa-2` beside it) flagged five clean-phase timings (p 0.004 to 0.026) with their controls drifted,
    which is inconclusive per metric and so can need a re-run. The strict reading, any unstable control making its
    scenario inconclusive, is `-StrictControls` of `Tools/Publish-BenchmarkVerdict.ps1` and was off because it would have
    made every hosted run inconclusive. When both sides have one library fingerprint (a change to the benchmark or its
    tooling only), a timing or memory flag is listed as noise and a rise in a deterministic budget still fails. A set too
    small to reach p < 0.05 cannot pass.
  - A manual dispatch with `benchmark_baseline` keeps its inputs, its default scenarios, its artifact and its three
    repetitions, publishes the same summary and stays green for a finding. Its concurrency group is now its own
    (`github.run_id`), so a push to the dispatched ref, or another dispatch of it, no longer cancels a measurement
    someone asked for (a merge to `main` would have cancelled one dispatched on `main`).
  - The decisions live in `Tools/BenchmarkGate.psm1` with the two step scripts `Tools/Get-BenchmarkScope.ps1` and
    `Tools/Publish-BenchmarkVerdict.ps1` (which also judges a local run: `-Reports <reports directory>`), and
    `Tools/tests/Test-BenchmarkGate.ps1` covers them: the scope rules against the receipt's inputs, the include closure
    of the benchmark executable and every module the scripts import; the pair on fixture merge commits; the conclusion
    on synthetic summaries, on the retained local and hosted sets and on every summary this repository retains, whatever
    its age; the summary, annotations and exit codes; and the workflow's wiring. `Get-LibraryInputPaths` is the
    comparator's one additive export. The performance contract, `docs/performance.md`, `Tools/README.md`,
    `CONTRIBUTING.md`, the testing contract and the performance skill describe it. Nothing visual changed, so the gallery
    is unchanged; the library, its API and every receipt format are unchanged.
- The Grid's bounded multiline cells are verified by 16 new tests in the Grid, Rendering, Accessibility and Embedded suites
  (plan `GridTextOverflow_2026-09-21`, the verification item), each comparing a scenario with a fresh twin painted on the
  same device and never with stored pixels. Ctrl+C and `OnCopy` of trimmed cells holding CR LF, U+2028 and U+2029, a
  zero-width-joiner emoji, a 5,000-unit word, decomposed accents and Arabic are exact across rows, columns and reordered
  columns; UI Automation's Name, Value and ValuePattern carry the same values, a 100,000-unit one included, and the bounding
  rectangle of a cell the viewport cuts is the clipped cell, at five scroll offsets and under a dragged scrollbar thumb.
  Decomposed accents paint the pixels of precomposed ones. A 100,000-unit value whose shaped prefix ends inside a surrogate
  pair, a zero-width-joiner sequence or a letter and its marks paints like a short twin. In a right-to-left flow the marker
  stays on the side its text reads to and each cell's ink in its cell. A cell narrower than a word keeps its ink inside, its
  ellipsis and its tooltip at every clamp. A cell the viewport cuts paints a shifted crop of its whole self at whole-row,
  scrollbar-dragged fractional vertical and fractional horizontal offsets. A new dpi, theme (light, dark, high contrast), font
  or density repaints like a fresh attach. Values that share a start but lay out differently never share a layout. The layout
  tables hold at a lowered ceiling and paint right after eviction, and the real tables stop at 16,384 entries, evict a least
  recently used way and halve when use drops. Device loss, a move between hosts and, on WARP in an embedded view, long French
  cells (marker, hide and show, device replacement, dpi) reproduce a fresh grid. Every test fails under at least one temporary
  mutation of the library (27 mutants, 33 pairs of a mutant and a test; the archived table names the assertion that failed,
  and the one pair that passes is an eviction order the pixel test cannot see, which the Grid test catches). Nothing in the
  library was wrong: the only library change is the diagnostics hook `Grid::DebugSetTextLayoutEntryLimit` (and
  `DebugGetTextLayoutEntryLimit`), which lowers the layout tables' ceiling for the test; the production ceiling is unchanged.
  One contract sentence was imprecise and is corrected: an entry the current or previous paint used is not evicted while a
  table can grow, but at the ceiling a full set gives up its least recently used way, which the Grid test pins on a 64-entry
  table running the same code as at 16,384.
  The fixtures that move a control between hosts moved from `DxUiTests.EditorControls.cpp` to
  `Tests/Controls/DxUiTestMovedControls.h`, and the tests share `Tests/Controls/GridMultilineFixtures.h`. The Grid reads no
  `FlowDirection`, so a right-to-left grid is not mirrored and paints the pixels of a left-to-right one (a finding, logged by
  the right-to-left test, not a change). x64 Debug, Release and ASan Debug runs of the Grid, Rendering, Accessibility,
  Embedded and MultilineText suites are archived under `Measurements/GridTextOverflow/2026-09-30/verification`. The API
  revision does not change (additive diagnostics accessors; a private member added).
- `docs/gallery` is regenerated from `448e924` by the Publish docs gallery workflow, which adds the `Tree / Multi-select`
  tile (#35) to all five theme sheets. The design system is republished as version 17 with those sheets and the Tree
  guideline, preview and styles that #35 changed, and `Specs/DesignSystem/design-system.json` matches its published index
  byte for byte.
  - The merge, toolchain and host-message plan moves to Done: its four library items are merged (#39, #40, #41, #43), the
    batch's hosted paired set establishes no regression, and each consumer tracks its follow-ups in a plan of its own.
  - The Tree multi-select plan records #35's hosted paired result and the regenerated gallery; RedPrism's pin bump remains.
- A window whose only semantic control is a Tree, a Grid or a masked TextField now exposes that control's parts to UI Automation
  (a dialog with one list or one field is such a window), and a client hears the events raised on them.
  - **The failure.** A client could not reach a one-control window's items (the window's element had no children), and UI
    Automation dropped every event raised on them. The multi-select Tree change recorded it as a known limit: "in a window
    whose only semantic control is the tree, UI Automation does not deliver events raised on its items", so the selection
    events a multi-select tree raises never reached a client of a window of that tree alone. A one-field window lost more:
    the text-changed and selection-changed events its field raises never reached a client, and the element a text range
    names as enclosing its text was not the window's.
  - **The cause.** Such a window collapses: its root element stands for the control, which has no element of its own. The
    root's children were nothing, though, and the control's fragments (a tree's items, a grid's headers, rows and cells, a
    masked field's reveal button) had a second element for the control as their parent, which had no parent. They formed a
    subtree nobody reaches from the window, and UI Automation does not deliver an event raised on an element whose parents
    do not lead to the window (with the root childless but the parents connected the events arrive, and with the children
    in place but the parents orphaned they do not). The selection container, containing grid and enclosing element of a
    text range, and the text events, were such second elements too.
  - **The fix** (`DxUi.Accessibility.cpp`). The window's element is the control's one element. Its first and last child are
    the control's first and last fragment, in the order the control's own element had them (the same two functions serve
    both), and the parent of a fragment is that element. One function, `CreateControlElement`, now makes the element of
    the control at a path, and returns the window's canonical element when a collapsed root stands for it. Hit testing, the
    focus answer, every event about a control (disclosure, focus, text, and the invalidation of a multi-select tree's
    selection, which the multi-select change had special-cased), the Selection container of an item or row, the containing
    grid of a cell and the enclosing element of a text range all use it. A status root keeps its other controls as its
    children. Embedded views never collapse, so they needed no change: their root element is the application's child and the
    control's elements follow it.
  - **Tests.** The Accessibility suite walks a UI Automation client from the window's element to the items, headers, rows,
    cells and reveal button and back (first and last child, siblings, parent, a search of the children, the selection
    container and the containing grid, a replaced tree's gone elements), and it listens at the window for the events raised
    on them and the text events a field raises. Each runs for a control that fills its window and for the same control
    beside a button, under the same expectations. The twins passed before the fix; the single-control tests failed, with no
    child below the window's element and no item event heard while an event raised on the window's element itself was
    heard. The multi-select Tree's selection-events test (selected, added, removed, invalidated, and silence) runs again for
    a tree that fills its window, and hears the events the library raises itself; it failed before the fix. The library
    raises no selection event for a single selection or for a Grid, so those are raised by the test on the elements the
    library hands out for the items. Eleven single-point mutants of the fix (each of the places above, the order of a grid's
    last child, the reveal button) each fail a named assertion. The focus change the host announces for the item the keyboard
    reached needs the foreground: the Menu suite tests it for a tree and a grid that fill their window and records a
    capability skip without a desktop.
  - **An embedded harness.** `Tests/Embedded/EmbeddedUiaBridge.h` plays the application: a window with a UI Automation
    provider of its own whose child is the view's root element, with the view's site adapted to it. The embedded suite
    attaches views of a Tree and a Grid to it and walks and listens to them with the same in-process client
    (`Tests/Support/UiaTestClient.h`, which the control suites now share): the walk from the application's element to the
    items and back, the events the view raises when it publishes a change, the events raised on the items, and the selection
    events a multi-select tree's view raises itself from `UpdateAccessibility`, which had no client harness. Mutants that
    orphan an embedded item, drop the view's focus event or drop its selection events fail them.
  - Specified in `UI_InputAndAccessibility.md`, `UI_ControlsAndLayout.md` (which no longer says a window of one tree gets no
    item events) and `Testing_Validation.md`; `docs/hosting.md`, the input-accessibility skill and the Tree plan's known
    limits describe both. API revision stays 3 (no declaration changed). Nothing visual changed, so the gallery is unchanged.
- Changes no longer conflict over the changelog or the plan index. A change records its changelog entry as one file under
  `Changes/` (`<yyyy-mm-dd>-<topic>.md`, one bullet; `Changes/README.md`), and `Tools/Fold-Changelog.ps1` folds the
  fragments into `CHANGELOG.md`, newest first. `validate-specs.ps1` checks each fragment's name and shape, and
  `Test-Docs.ps1` covers the fold. The WIP plan index lists one plan per entry, separated by blank lines, so updates to
  different plans merge cleanly. On 30 September five branches each prepended an entry or edited a neighbouring index
  row, so they merged one at a time and ran CI again after each re-merge.
- API revision 3, with a rule for when the revision changes and a validated list of what consumers may call.
  - **Why.** Three changes since revision 2 could break a pinned consumer, yet the revision stayed at 2. A consumer moving its
    pin to this commit or a later one sets `apiRevision` to 3 in `Dependencies/DxUi.lock.json` and makes these changes:
    - **Renamed interfaces (#29).** `IDxGridModel`, `IDxGridDelegate`, `IDxTreeModel` and `IDxTreeDelegate` are now
      `IGridModel`, `IGridDelegate`, `ITreeModel` and `ITreeDelegate`.
    - **No Python tools (#30).** A consumer that ran the Python build-matrix validator runs
      `validate-build-matrix.ps1 -Root <consumer root>` instead.
    - **Registered window messages (#41).** DxUi's private window messages are registered by name, so a consumer:
      - drops any DxUi `WM_APP` value it copied;
      - forwards every message to `HandleMessage`, including registered ones (0xC000–0xFFFF);
      - posts the menu-bar hover with `ContextMenu::PostMenuBarHover`.
    - **New output fingerprint.** The consumer output fingerprint includes the revision, so the first build after the
      move uses a fresh dependency output directory.
  - **The rule** (`Specs/Build/Build_ToolchainAndConsumption.md`).
    - The revision increments when a consumer built against the previous one could stop compiling, linking or behaving as
      before without changing its own code. Additions do not count.
    - Instead of incrementing, a change may keep the old form working for one revision. The alias has no `[[deprecated]]`
      attribute, because consumers compile with warnings as errors; the changelog names it instead.
  - **The consumer interface.** `capabilities.json` now lists what a consumer may call or import:
    - three scripts, with the parameters consumers pass;
    - five module functions, with their parameters;
    - the four MSBuild entry files;
    - the public header root.
    `validate-dependencies.ps1` fails when a listed entry disappears, a listed function is no longer exported, or a listed
    parameter is renamed. It reads scripts and modules from their parse trees, and new parameters pass.
  - **Single source for the revision.** `Get-DxUiConsumerBuildIdentity` and `test-consumer.ps1` read the revision from
    `capabilities.json` instead of hard-coding 2. The docs, the consumer-integration skill and the README say revision 3.
- The described-menu memory waiver is removed (plan `MenuDescriptionMemory_2026-09-27`). It accepted up to 1,175,552
  clean-round private bytes (+4.6%) that the September 21 pairs measured for described native menus. A local paired
  set of six runs per side (`e47c836` against `6f769ab`, the hosted set's harness) now finds +0.36% (p = 0.70), and dirty
  -0.89% (p = 0.56), within the bands, as the hosted set did (-0.50%, -0.70%). Described menus carry no memory envelope
  anymore; the receipts are under `Measurements/MenuDescriptions/2026-09-30/paired-local`.
- `TestMenuSurvivesAWindowClosingItFromSetCursor` runs instead of skipping everywhere. Since it was added (PR 29) it
  skipped in every run, local and x64 CI alike, as "another window covers the menu-closing window". On a developer
  desktop the cover was the desktop application's own window, which takes the foreground back while the suite runs and
  rises above the test's non-topmost window. The window is now topmost, and the skip names the covering window's
  class and process. The full Menu suite runs with no skip on an interactive desktop.
- Consumers can restore current pins again. #22 added measurement receipts with tracked paths of up to 176 characters.
  A consumer restores its pin under `<root>\.build\dependencies\DxUi\source\<commit>\`, and Git without long paths
  fails there once the full path passes 259 characters. RedXe's `main` CI has failed at restore since it pinned
  `6b34456`, and RedSalamander could not restore `a0b4934` from `D:\RedSalamander`.
  - Every tracked path is now at most 150 characters, so any consumer root of up to 35 characters restores.
    `validate-dependencies.ps1` rejects a longer tracked or untracked-but-unignored path
    (`Build_ToolchainAndConsumption`).
  - 767 evidence files were renamed, with their bytes unchanged: CI artifact directories dropped `native-`,
    `Performance-*` receipts keep 8 of their 32 run-id digits, and `associative-cache-rejected` became
    `assoc-cache-rejected`. Hash lists and manifests name the new paths, and each packet's README records the rename.
- The Menu suite's real-client focus fixtures (the click that activates a window UI Automation has or has not seen, and
  the reactivation of a seen window) no longer fail when another application takes the foreground (plan
  `SeenWindowReactivation_2026-09-30`, item 3). One failed a local Debug run while the desktop application and the Start
  menu took it. They now play each attempt with windows of their own through `RunUntilForegroundHeld`
  (`Tests/Controls/DxUiTestHelpers.h`), the multi-window form of `RunWhileForegroundHeld`, which is now written on top of
  it. A failed expectation records the first failure, with the names the client heard, instead of ending the test, and
  an attempt that another application took the foreground from, from any of its windows, is played again, five times at
  most. The attempt that kept the foreground decides the test, and one that never did records a skip naming the thief.
  Under `--foreground-thief` all three record that skip after five attempts, and never fail. Item 7's first version,
  announcing every move of a gain's turn, and removing the reactivation announcement each still fail their test.
- Activating a window UI Automation has seen announces its focused control (plan `SeenWindowReactivation_2026-09-30`).
  UI Automation answers the first focus event of a window with a call of the fragment root's `GetFocus`, and its later
  ones from whether the window's root element has the keyboard focus, which it does not while the focus is inside a
  control. The host announced nothing for what a gain focuses or restores, so switching back to such a window (Alt+Tab)
  was reported by nothing, and a screen reader did not say which control had the focus. The host now reads, as a gain
  begins and before it publishes anything, how many `GetFocus` calls have begun on the window. When any had, it
  announces the focused element once the gain's message-loop turn ends: the restored control, the one the activation
  focused, or the window when no control has focus. It does not when it already announced a move of that turn (the
  click that activates the window) or when the root element stands for its single focused control, which UI
  Automation reports itself. A window's first activation stays the answer of its first `GetFocus` call, with no
  duplicate. The message the host posts at a gain now names its turn, so the message of an earlier gain, which the
  window lost before the loop turned, no longer ends a later turn. The WindowHost suite tests the decision without a
  desktop, including a stale turn message and a single-control root. The Menu suite reactivates a seen window with an
  in-process UI Automation client, once restoring a control and once focusing the first, and requires the client to
  hear that control once. Five mutants each fail a test. API revision stays 2 (additive diagnostics accessor
  `ControlHost::DebugGetReactivationAnnouncementCount`; private members changed).
- Window-host UI Automation providers resolve their control without scanning the tree (plan
  `ReliabilityAndFollowUps_2026-09-30`, item 6): every provider call searched the published records for its control's
  path (several times per call, so a client walking every element of a window paid for the whole tree on each one), and
  every event searched the live tree for its control. Each snapshot now carries lookup tables built as it is published
  (records by path, hit rectangles by kind, path and item, and control addresses), so a provider call examines a few
  table slots and an event a search of the sorted addresses (about log2 of the records) and a walk down its path. In a
  window of 1,960 buttons a `Navigate` call examined 4,901 records on average (9,796 at most) and now 5.8 (21), a
  property read 2,942 (5,880) and now 3.5 (15), `get_BoundingRectangle` 2,942 (3,921) and now 3.4 (11), a pattern
  query 2,942 (5,880) and now 3.5 (15), and an event's control lookup 1,002 tree nodes (2,001) and now 17 (17); a tree
  of 245 buttons costs the same per call as one of 1,960. What a provider or event reaches is unchanged: the tables
  describe the snapshot's own tree, a control they hold is confirmed against the live tree before it is used, one they
  do not hold (added since the publish, hidden, no element) is searched for there as before, and stale elements still
  answer `UIA_E_ELEMENTNOTAVAILABLE`. What lives inside one control (a tree's items by id, a grid's rows and cells) and
  hit testing a point still scan. Test-only diagnostics count what resolutions examine, resolve an event's path and
  check the tables against a scan of the records.
- A click that activates a window announces the clicked control once (plan `ReliabilityAndFollowUps_2026-09-30`, item
  7): the click sets its control after the window's `WM_SETFOCUS`, in the same turn of its message loop and before UI
  Automation has acted on the system's activation focus event, and the host announced that move besides the event, so a
  client could hear the clicked control twice. What the event reports depends on what UI Automation knows of the window:
  the first focus event of a window it has not reported before is answered with a call of the fragment root's
  `GetFocus`, on whatever thread, which reads the published snapshot when it runs, and its later ones without
  `GetFocus`, from whether the window's root element has the keyboard focus, which reports nothing while the focus is
  inside a control (observed on Windows 11 build 26200). A window that gained focus now leaves a focus move of that turn
  to the event only while no `GetFocus` call has ever begun on it, and announces the move itself otherwise (at worst as
  a duplicate, never not at all): each call counts itself in the window's provider target before it loads the snapshot,
  and the host reads the count after it stores the snapshot of the move, all four operations sequentially consistent, so
  with the count at zero every call that follows loads the snapshot after the store and reports the clicked control. The
  host posts itself a message at the gain whose dispatch ends the turn (as does losing focus, or 500 ms without it,
  should a window procedure never hand it to the host); a click in the window that is already active, or any move in a
  later turn, is announced by the host as before. The WindowHost suite tests the decision without a desktop (a first
  gain's move left to the system and announced once a call has begun, a window asked before, the turn's three ends, and
  a call that a test gate holds on a thread of its own before it counts itself), and the Menu suite plays a click that
  activates a window with an in-process UI Automation client in both cases: a window UI Automation has asked before (the
  client hears the clicked control once, and last) and a first activation whose `GetFocus` call the gate holds until
  after the click (it hears the clicked control as often as it hears the control of a first activation, and never the
  control the activation focused on the way). A window procedure must pass the private message (`WM_APP + 0x06D`) to
  `HandleMessage`, as it does the accessibility ones. API revision stays 2 (additive diagnostics accessors
  `ControlHost::DebugIsInFocusGainTurn` and `DebugGetFocusMovesLeftToSystemCount`; private members changed).
- A hung control test ends the run with its name instead of holding a CI job (plan `ReliabilityAndFollowUps_2026-09-30`,
  item 12). On the pull-request run of PR 30 the x64 ASan Debug job printed nothing for the 35 minutes between starting the
  Menu suite and the job's 40-minute limit, and its log named no test. Every control test a suite runner starts through
  `DXUI_RUN_TEST`, and every fixture suite without named tests, now runs under a watchdog: one thread waits for the deadline
  on a condition variable (it never polls) and, when a test outlives it, writes `TIMEOUT: <TestName> after <N> s` and
  terminates the process with exit code 124, since a stuck test cannot be unwound. The deadline is 300 s, forty times the
  slowest of the 816 non-foreground tests under AddressSanitizer (7.5 s); `DxUi.ControlTests.exe --test-timeout=<seconds>` and
  `test.ps1 -TestTimeout <seconds>` set it and 0 turns it off. Every run prints its deadline, every `[DONE]` marker carries the
  test's duration, and `test.ps1` reports a failing suite's exit code and `TIMEOUT:` line beside the last lines of its log
  (`Tools/SuiteFailure.psm1`) and prints every capability skip under its suite as `skipped <Test>: <reason>`, so a CI log
  shows which tests a missing desktop or foreground left unrun without the uploaded suite log. The three resource fixtures report each sample, so their deadline bounds a cycle. A hidden
  `--watchdog-self-test` switch runs a test that never returns, and `Tools/tests/Test-TestWatchdog.ps1` asserts the exit code,
  the line and the time, and that with the watchdog off the same test still hangs. The audit of the Menu, NativeTextInput and
  resource suites found no unbounded polling loop, `INFINITE` wait or UI Automation wait without a deadline, but two ways a
  test could still hang: a driver thread that gave up before it found its popup left the owner thread in `ContextMenu::Show`'s
  modal loop for good (every driver now starts with `DismissMenusIfDriverFails`, which a new test with a driver that fails
  at once requires to close the menu, and a source scan requires in every driver), and a UI Automation client thread was
  joined after a pumped wait of 3 s although its teardown may need the pumping thread (the Menu and Accessibility tests
  that join one now wait as long as its setup was allowed, 20 s, and fail the test). Tests and tooling only: no library code
  changed, and the five gallery sheets are byte-identical, so `docs/gallery` needs no update.
- A `Grid` that stops painting returns its retained text layouts (plan `ReliabilityAndFollowUps_2026-09-30`, item 9):
  hidden itself or under a hidden ancestor (an unselected tab page, a collapsed panel or page host), in a hidden
  embedded view, detached from its host or given another model, it releases its layouts, their key strings, its tables
  and its ellipsis sign at once, and showing it lays out only the cells it then shows, once. Until now such a grid kept
  its last paint's layouts until a next paint that might never come. A painting grid holds one layout per cell it drew
  last, however far it has scrolled (28 in 32 entries for a 6x4 multiline test grid, 66 in 128 for 10x6, 44 in 64 for
  ten single-line rows) with 6 to 12 KB of key strings and 5 to 14 KB of tables; the layouts are the bulk, about 20 KB
  of process heap each (570 KB for the 6x4 grid, 934 KB for the single-line grid, measured in Release as what a hide
  returns). Painting, the layouts' lifetime while painting and its allocations are unchanged. The hook is a protected
  `Control::OnHidden`, which panels and page hosts forward; a hidden or minimized native window keeps its layouts.
  With this attribution the developer accepted the retention the review follow-ups introduced for their frame rate
  (`Default` dirty rate +11.3%, p = 0.029, over both 2026-09-29 sets): the performance contract's accepted Grid layout
  retention bounds it to one layout per cell of the last paint, and none while the grid is not painting.
- Publishing `docs/gallery` after a merge is no longer a manual copy (plan `ReliabilityAndFollowUps_2026-09-30`, item
  11): the manual `Publish docs gallery` workflow (`.github/workflows/gallery.yml`) regenerates the gallery from a native
  x64 Release build with `gallery.ps1 -PublishDocs`, validates the specifications and commits it to the branch it runs
  on. Like the formatting workflow's apply mode it runs only on `workflow_dispatch` with an explicit boolean input, holds
  `contents: write` for that one job, pushes normally and never forces, and never runs on `pull_request_target`. It
  commits only when a sheet, the HTML index or the README changed (`generation.json` records the source commit and so
  differs after every commit); `Tools/Commit-Gallery.ps1` makes that decision and is tested against fixture repositories.
  `docs/gallery` itself was last rendered on a hosted runner from `ed1dea9`, before PR 29's visual changes; it is
  regenerated here on the developer machine from the final sources (`main` and this tree render byte-identical sheets
  there), and the design system is republished with those sheets and the guidelines PR 29 changed.
- One validation entry point (plan `ReliabilityAndFollowUps_2026-09-30`, item 10): `validate.ps1` runs the five
  validators and the tooling tests, each in its own process, reports every failure before it fails, and is what CI's
  validation job runs; `test.ps1` now also runs the tooling tests. The validators' file scans no longer enter a nested
  git checkout (a directory other than the scanned root holding a `.git` file or directory, such as an agent's worktree
  under `.claude/worktrees`): validating a main checkout counted every worktree's copy of the Markdown (1,069 files
  instead of about 214), so a half-edited worktree could fail it. Every tooling test script now sets strict mode itself,
  which a tooling test requires: `test.ps1` is strict and the scripts it calls inherit it, so the new watchdog test passed
  11 of 11 cases alone and failed 6 under `test.ps1` (`.Count` on a function's output unrolled to one line or none).
- Paired sets can establish a result on a noisy machine (plan `ReliabilityAndFollowUps_2026-09-30`, item 4):
  `performance-paired.ps1 -Repetitions N` (default 3, at most 10) repeats the interleaved A, B, B, A pass, so each side
  has 2N runs, and judges every phase and metric on all runs at once: an exact two-sided Mann-Whitney U test (counted
  over the observed ranks, ties included, no approximation) of the baseline run medians against the candidate's, with
  the median shift and the metric's band (5% timing and FPS, 2% process memory). A metric is `regressed` or `improved`
  only when p < 0.05 and the shift exceeds the band, and any rise in an exact budget (surface bytes, replacement peak,
  allocations) in any candidate run is `regressed`; a set with a regressed metric is `advice-required`. Same-binary
  spread is reported, not a veto. Six runs against six reach p = 0.0022 when completely separated; two against two
  cannot reach 0.05. The first pass keeps its receipt and comparison names, and `Compare-PerformanceSet` in
  `Tools/PerformanceComparison.psm1` is tested on synthetic receipts. The performance contract and guide state the rule.
- `performance-paired.ps1` compares two trees (plan `ReliabilityAndFollowUps_2026-09-30`, item 5): `-BaselinePath` and
  `-CandidatePath` measure existing DxUi working trees as they are, uncommitted work included, with this checkout's
  harness written into them for the run and their files put back afterwards. A pair with a named tree is refused when
  the two library source fingerprints are identical instead of when the commits are; revisions keep the commit rule.
  `summary.json` records each side's revision or path, commit and fingerprint. The receipt's source fingerprint and
  benchmark input list moved unchanged into `Tools/PerformanceComparison.psm1`, and `Tools/PairedRun.psm1` with its
  tests owns tree selection, the refusal rules, named-tree validation and the harness overlay.
- A moved control is told what it now inherits (plan `ReliabilityAndFollowUps_2026-09-30`, item 8). A control's flow
  direction and density are inherited through its parents and a parent's own change is announced to its children, but
  a move (`ControlHost::SetRoot`, `PageHost::SetPage`, `Panel::AddChild`) announced nothing, so a control that keeps an
  arrangement for them kept the one of its old place: a `ColorPicker` (its steppers, hex field and buttons), a
  `NumericStepper`, a `TabControl` (its header, unless its host changed too) or a horizontal `StackPanel` moved out of
  a right-to-left parent stayed mirrored, and a `Tree` or `Grid` moved between densities kept its row metrics.
  `Control::Reparent` (which `SetParent` calls, and `SetRoot` and `SetPage` use in place of `SetParent` plus
  `PropagateHost`) compares what the control inherits before and after and announces `OnFlowDirectionChanged` /
  `OnDensityChanged` once, in its final place, only when a value differs: adding a child that inherits what its parent
  has, replacing a root and clearing a panel announce nothing, while a child added under a right-to-left or compact
  parent, and a root arriving in a compact host, now hear what they inherit. `ColorPicker` also releases its gradient
  brushes and their Direct2D device reference when its host changes instead of holding the old host's device until its
  next paint, and `Panel::ClearChildren` skips the empty slot a child moved out through `GetChildren()` leaves (it
  dereferenced it). The menu bar and the text field key their layouts on these inputs and were never stale. API
  revision stays 2 (additive diagnostics accessor `ColorPicker::DebugHasCachedBrushes` and protected
  `Control::Reparent`).
- The described-menu memory check is deterministic. `DebugGetContextMenuResources` (a test-only diagnostics hook) counts
  the live menu popups, the text layouts their described rows hold and the accessibility records of menu-popup
  snapshots, exactly and whatever the renderer and the allocator keep; the fixture asserts that all three return to
  their value before the menu opened after it closes while a client holds eight row elements. It no longer bounds the
  process heap, which a software renderer's surfaces and caches (WARP, or the Basic Render Driver of a GPU-less
  runner) swing by up to about 3 MB, and it now runs under AddressSanitizer too. A window-host provider that pins a
  snapshot, a target that keeps its last snapshot after the window closes and a popup that is never freed each fail it.
- NativeTextInput's focus fixtures survive another application taking the foreground. Windows then deactivates the
  window and the host releases its native text session, TSF document included, as designed; the desktop application
  hosting a session did so 30-95 ms after each test window activated and failed the TSF document fixture in three of
  six local runs. The four fixtures that pump after taking focus repeat their sequence (`RunWhileForegroundHeld`, five
  runs at most) until no application takes the foreground and then make exactly their former assertions; when one takes
  it every time they record a capability skip naming its executable, and a regression with the foreground held still
  fails. Two deterministic fixtures deliver the takeover as Windows sends it, and `DxUi.ControlTests.exe
  --foreground-thief[=<minMs>,<maxMs>]` reproduces the desktop application on demand.
- The control-test runner runs single tests: `DxUi.ControlTests.exe --suite=<Suite> --test=<Name>[,<Name>...]` and
  `test.ps1 -Suites <Suite> -Tests <Name>[,<Name>]` run only the named test functions of the suite. Every suite runner
  registers its tests as `DXUI_RUN_TEST(TestName);`, which checks the filter and prints the test's `[START]`/`[DONE]`
  markers. A name no selected suite registers, a malformed list or a fixture suite without named tests fails the run
  (exit code 2) instead of passing with nothing run, and a filtered `test.ps1` run keeps its own log and receipt
  (`*.filtered`), so it never replaces the receipt of the whole suite.
- Repository tooling is PowerShell only (plan `PowerShellTooling_2026-09-30`): the spec, skill, dependency,
  inherited-test and build-matrix validators, the performance comparator and their tests are PowerShell modules and
  scripts, so `test.ps1`, the validators and CI need no Python, pip or PyYAML. The comparator reproduces every stored
  paired comparison under `Measurements` exactly. New root entry points `validate-test-port.ps1` and
  `validate-build-matrix.ps1` join the other validators, `Tools/tests/Invoke-ToolingTests.ps1` runs the tooling tests,
  and `Tools/Install-ClangFormat.ps1` installs the checksum-pinned formatter that `format.ps1` now finds first.
- Follow up the review's reported items as decided (plan `ReviewFollowUps_2026-09-29`):
  - Multiline `Grid` cells keep their shaped layouts in 32-way set-associative tables keyed by a library-owned mixed
    hash of the value and layout box, growing (to 16,384) while the values of the current and the previous paint crowd
    a set: a repaint of unchanged cells shapes nothing and a one-row scroll either way shapes only the entering row
    (scrolling up no longer evicts the rows still in view), for any number of distinct visible values. Values whose
    visible text is the same share its omitted-tail layout through a keyed table instead of a scan of every entry. Key
    and display strings reuse power-of-two storage, so dirty frames allocate no more than the direct-mapped cache did.
    A value shapes only what it can show, wrapped or on one line: a 100,000-unit cell lays out a few hundred units
    (243 at `SetLineClamp(1)`, where the old prefix never stopped; 971 at a clamp of 1,000 in a short row, sized by the
    lines that fit), and it is retained by that prefix, so its repaint and hover shape nothing and another value
    starting the same way shares it. Keys round layout boxes to 1/64 DIP, so rows at heights such as compact density's no
    longer miss after a scroll. The omission marker takes the direction of the text it ends, read by character (an
    emoji ending Arabic text no longer sends it right), and trailing lines of other spaces or default-ignorable
    characters add nothing. A `MultilineGridDistinct` benchmark scene gives every cell its own text.
  - Single-line `Grid` cells keep their caption layouts in the same table instead of laying the caption out on every
    paint and every hover, with pixels identical to the previous centred-text draw; a long leading-aligned caption
    shapes only the prefix its cell can show (363 units for a 100,000-unit caption over three paints).
  - Window hosts raise UI Automation focus changes as focus moves inside their focused window, naming the focused
    tree item or grid row as GetFocus does, and the window itself once no control has focus; a window that lost the
    foreground announces nothing, and the window's own activation is left to the system's focus event. An element's
    SetFocus moves logical focus before Win32 focus, and UI Automation's SetFocus no longer holds the accessibility
    mutex while the host runs callbacks and raises events. A window-host element (tree items and grid rows too) whose
    control was removed or replaced at the same path reports `UIA_E_ELEMENTNOTAVAILABLE`, with runtime ids from a
    per-process serial that no later control reuses, and such a republish, a whole-tree `SetRoot` included, raises
    StructureChanged. A child of a collapsed status root reports its own events. A focus callback that removes its
    control leaves no focus behind (a rootless host keeps a live one); a control disabled or removed while focused
    loses focus, published, at the host's next message; a republish never touches a focused control its panel removed.
  - While a menu is open its popups show the arrow cursor and a window of the menu's thread outside them chooses its
    own; closing lets that window choose again (except when the owner's destruction closes it). Closing a described
    menu returns all its memory, even while a client holds its row elements.
  - A disclosure's chevron rotation starts at its first animation tick (so a change made while hidden rotates once
    shown) and a gap in the ticks pauses it; unsupplied alert colors keep distinct, readable default tones outside high
    contrast, and a derived partner is black or white by contrast measured as the pair paints (4.5:1 for any supplied
    fill, translucent ones over the window background included);
    right-to-left tab titles, `NumericStepper` labels and units and the `ColorPicker` hex caption read right to left
    from their start; `NumericStepper::SetStepButtonNames` (default "Increase" / "Decrease") and `ColorPicker::Labels`
    step-button names, caption and swatch widths (bounded to 4,096 DIPs) serve translated captions.
  - Source-breaking renames drop the repeated namespace: `IGridModel`, `IGridDelegate`, `ITreeModel`, `ITreeDelegate`,
    `RunModalLoop`, `IsRenderStageActiveForDebug`, `EmitRenderMutationBlockedForDebug`, and in `DxUi::Typography`
    `Spec`, `GetSpec`, `PerfEmitter`, `GetPerfEmitter`, `SetPerfEmitter`, `EmitPerfCounter`, `FontFamilyCacheEntry`,
    `TextFormatCacheEntry`, `GetMeasurementCacheMutex`, `GetFontFamilyCache`, `GetTextFormatCache`,
    `kFamilyCacheMissMetric` and `kTextFormatCacheMissMetric`. No aliases remain; consumers rename when they move
    their pin. API revision stays 2, as for the earlier modal-loop rename.
- Fix defects found by reviewing the last fifteen days of changes (plan `ReviewFixes_2026-09-29`):
  - Captured drags: the embedded rule resolves the capture through the live tree before touching it (a destroyed
    captured control was read after free) and requires every ancestor to stay visible and enabled. WindowHost now
    cancels a drag whose control or ancestor is disabled or hidden (`OnCaptureLost`) instead of dropping the capture
    silently and leaving the control mid-drag.
  - `Splitter`, `NumericStepper`, `ColorPicker` and `TextField`'s focus bar and button hovers skip a draw when no
    solid brush is available, as the shared helpers do. `Splitter` keeps its separator inside an extent smaller
    than both pane minimums and is exposed to UI Automation as a Thumb with RangeValue.
  - `ColorPicker` keys its gradients by a retained `ID2D1Device` (a recreated device context could reuse the cached
    address and fail every preparation with D2DERR_WRONG_RESOURCE_DOMAIN). The gradients are hue-independent and
    placed by transform, so hue drags and moves create no resources. The field being typed in keeps its text, caret
    and undo history; a canceled component edit is followed; Escape in the hex field cancels; runtime flow changes
    re-arrange the fields; right-to-left flow mirrors the saturation axis the keys already mirrored.
  - `NumericStepper` ends every previewed edit with Commit or Cancel (an unparsable edit reverts with Cancel),
    commits text changed without focus (UI Automation), re-rounds on `SetDecimals`, never sticks on a step finer
    than its decimals, reads full-width and Arabic-Indic digits, and rewrites its field only when the text changed.
  - `Tree` row drags never target the dragged row's own subtree, follow model changes and wheel scrolls, decide the
    drop at the release point, cancel on a second button, `SetModel` or `SetReorderEnabled(false)`, treat id 0 as an
    ordinary row, paint without a per-frame id scan and repaint only when the drop changes. Row `iconText` again
    uses the UI font unless it is a private-use glyph (letter icons had rendered as missing-glyph boxes).
  - Multiline `Grid` cells no longer draw with `D2D1_DRAW_TEXT_OPTIONS_CLIP` on their fractional layout box (it cut
    the last line's descenders and accounted for most of the multiline memory growth: dirty-round private bytes fall
    about 5.5 MB on the MultilineGrid fixture); trailing NEL/VT/FF and blank tail lines add no ellipsis; any
    trimming offers the tooltip; and a scrolled single-line caption offers its full value.
  - Described menus paint Info-row descriptions, render color glyphs, raise UI Automation focus changes as the
    keyboard moves through rows, and a UIA SetFocus on a popup root no longer dismisses the menu. Window-host
    UIA event providers no longer pin a full accessibility snapshot each while a client listens.
  - Right-to-left `Checkbox` and `RadioButton` captions sit beside their indicator. `ProgressBar` rejects non-finite
    values and an empty indeterminate bar requests no frames. `Slider` no longer drops a change as small as its
    smallest step.
  - `performance-paired.ps1` judges same-source controls two-sided (`unstable-control`), fixes `-SkipBuild` and
    annotates findings in CI; `performance.ps1` never re-stamps a stale receipt and keeps one default receipt per
    scenario. API revision stays 2 (additive; private members and one Tree debug field changed).
- Honor reduced motion in `ProgressBar`: an indeterminate bar rests its segment centered, requests no animation
  ticks and paints identically every frame; restoring motion resumes the 2 s sweep. `Tick` re-seeds when the tick
  clock moves backwards and drops whole loops from long gaps, so no elapsed time can corrupt the sweep phase.
  API revision stays 2 (additive diagnostics accessor only).
- Never paint status invisibly: `MakeThemePalette` still copies supplied alert colors, but a zero-alpha alert
  color, including the `ThemeColors` zero default, falls back to `windowBackground` for fills and `text` for
  text. High-contrast themes without alert colors now show toned grid rows, tone badges and throughput limits.
- Add the editor consumer controls `Splitter`, `NumericStepper` and `ColorPicker`: preview/commit/cancel notifications,
  keyboard operation, right-to-left mirroring, disabled and focus-visible states, and the public `HsvFromArgb` /
  `ArgbFromHsv` / `ParseHexColor` / `FormatHexColor` helpers. `WindowHostCursorKind::VerticalResize` maps to the
  vertical resize cursor. Catalog/factory count is 30. API revision stays 2 (additive).
- Paint `Slider` like the Windows volume flyout: a 6 DIP capsule track (fill and remainder the same thickness), a fixed
  20 DIP gray chrome disc, and an accent inner thumb that matches the track at rest and grows to 16 DIP on hover
  (12 DIP pressed). Pointer hit testing stays an unpainted 48 DIP band with a 24 DIP grab radius. Embedded
  `DispatchPointer` synthesizes control double-click (word selection) using the system interval and a 16 DIP slop.

- Release the embedded surface on `SetVisible(false)` and zero-extent `Prepare`: `surfaceBytes` reports 0 while
  hidden or zero-sized, and the next visible sized preparation reallocates exactly one surface with identical pixels.
  `AdvanceAnimation` no longer marks the view dirty unconditionally; every `Tick` that changes visual state
  invalidates (caret blink flips, button/page transitions, tooltip show/hide, grid/tree/menu animation), and
  `ControlHost::RequestAnimation` wakes an embedded view only when animation becomes requested, so paint-time
  requests (indeterminate progress, busy grids) no longer re-dirty the view inside every preparation. Bound the
  per-host solid-brush (256) and configured-text-format (96) caches with a trim at preparation/paint start, report
  `cachedBrushes`/`cachedTextFormats` in `EmbeddedStatistics`, and gate the complex benchmark at zero clean-round and
  64 (Release) / 320 (Debug) dirty per-frame C++ allocations. API revision stays 2 (additive).
- Add `PageIndicator`: a bottom strip of dots for paged surfaces. Fewer than two pages paint nothing and are not
  hittable. Click, Left/Right/Home/End and `SetSelectedIndex` share one selected index; only user input fires
  `SetOnSelected`. Catalog/factory count is 27.
- Deliver API revision 2 through one DxUi.lib: public controls, a 26-control catalog/factory, neutral themes and
  diagnostics, and native plus supplied-device embedded hosting. Foundation is part of the same archive.
- Separate dirty preparation from allocation-free D3D11 composition; support logical capture, DPI, visibility,
  device replacement, shared device pools, and slider preview/commit/cancel notifications.
- Add a public toggle/slider consumer, relocated exact-pin consumption tests, five-theme all-control gallery,
  supplied-device WARP regressions and all 853 reusable inherited runtime cases. Record the 88 exclusions.
- Add revision-checked embedded text snapshots, application-side TSF/clipboard services, and lazy embedded UIA
  attach with synthetic tests. Close library extraction and the first RedXe pin/synthetic adapters (`redxe-adapter`).
  Matched performance and real IME/AT remain RedXe AV gates.

- Make this repository the canonical home of DxUi: editable src/Controls and Tests/Controls, neutral namespace,
  one frame runtime, historical provenance metadata and explicit pending dependencies; remove the duplicate tree.

- Bootstrap independent private repository, guidance, skills, design contracts, validators and build/CI entrypoints.
- Preserve source/test provenance from RedSalamander and extract application-independent frame-runtime foundation.
- Plan RedXe-first control/embedded-host integration; retain RedSalamander migration as a separate HOLD plan.
