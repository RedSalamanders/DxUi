# Control guide

For a native host, call `SetNativePresentationVisible(false)` on its owner thread
when the application knows that presentation is unnecessary. It stops drawing and
animation subscriptions until a true signal requests a full frame. The method
does not hide, activate or change the input state of the HWND. It reports
E_UNEXPECTED for embedded or unattached hosts; embedded callers use
`EmbeddedHost::SetVisible`. The application owns occlusion detection and event
delivery; DxUi adds no polling or global window tracking.

Custom native title bars can use square `ButtonAppearance::Caption` and
`CaptionClose` controls for neutral and red close-button hover/press feedback.
High contrast retains its system colors. Hosts can pass nonclient hover/leave
messages to `ControlHost::HandleMessage` while retaining default processing;
caption hit testing and activation remain the consumer's responsibility.

Quiet document chrome can opt into `ButtonAppearance::Subtle`, `Outline` and checked `Tab` while preserving
ordinary Button invocation and TogglePattern. Text buttons support `SetLeadingIcon` and `SetShortcutText`;
the consumer owns shortcut dispatch. `TreeAppearance` exposes the pane ground and optionally suppresses
decorative expanders without flattening hierarchy. Document editors can omit decorative focus chrome with
`RichTextEditorAppearance::drawFocusIndicator=false`; high contrast always retains its indicator.

`RichText::SemanticSpacing` adds optional per-heading margins and container indentation without removing real
blank-source caret lines. Quiet Tree decoration includes neutral count badges and accessible state dots. A subtle
Splitter keeps its original resize hit geometry while painting only a thin idle seam.

RichTextEditor supports file-reference paste and caller-serviced native images.
Read-only Source mirrors can call `SynchronizeReadOnlySourceSnapshot(snapshot, selection)` on their owner thread
to share immutable text storage. The mirror keeps its own revision and independent parser; incompatible targets
or invalid source boundaries return false without changing state. Callbacks follow the ordinary selection path.
An owner may additionally call `TryAdoptReadOnlyMarkdownSyntax(snapshot, completedSyntax)` to reuse an exact
canonical parse. It keeps the mirror's own revision/document identity, source coloring, selection, scroll and
history. `S_FALSE` leaves independent parsing available; `E_OUTOFMEMORY` preserves the previous publication.
Rebuild consumers with the matching pinned headers and library, as for other source-coordinated API additions.
Remote HTTP(S) requests require explicit `SetRemoteImagesEnabled(true)`; the
caller owns network transport, and disabling immediately retires remote pixels
while retaining local image work. See [image resources](rich-text.md).
File drag-and-drop uses an application-owned, revocable STA adapter and guarded prepared caret hit testing; its
[plan](../Specs/Plans/Done/RichTextFileDrop_2026-10-20.md) retains the remaining qualification obligations.

ScrollPanel forwards secondary clicks to content children at their scrolled coordinates; scrollbar interaction
uses the primary button. A double-click reaches the child under the pointer as that child's double-click and the
scrollbar as a press, so a second click on the track pages again. A second button pressed during a forwarded gesture
reaches the child that owns the gesture, and only the release of the gesture's own button ends it. A wheel at the
scroll bound repaints nothing and returns unhandled, so a nested ScrollPanel passes it to the panel around it. A custom
control that needs the middle button's release overrides `OnMouseMiddleUp`: both hosts deliver it to the captured
control or the control under the pointer, and a ScrollPanel forwards it to the child under the pointer, or to the child
that owns its forwarded gesture, in content coordinates. A ScrollPanel takes no capture for a middle press unless the
child captured the pointer itself. Pointer and keyboard
menu anchors account for nested scroll offsets, including through PageHost and for Tree/Grid delegates. A keyboard menu
opens at the control's reading-order start (its right edge in a right-to-left layout), kept inside the visible scroll
viewports when the control is scrolled out of view. Extracting a RadioButton with `TakeChild` removes its effective association with the
former group, so it remains safely selectable if that group is retained or destroyed. Configure its new group
after adoption when mutual exclusion is required.

All controls below are declared in [DxUi.h](../include/DxUi/DxUi.h), available through
[ControlCatalog.h](../include/DxUi/ControlCatalog.h), and shown in the [gallery](gallery/README.md).
Use `Panel::AddChild<T>(...)` for typed construction or `CreateControl` for catalog-driven construction.
Set bounds, visibility, enabled state and content before preparation. Mutate controls/models on the UI thread.

**Reduced motion.** While `ThemePalette::reducedMotion` is on, `reducedMotionForm` selects the form. `Remove`, the
default, lands every change at once. `Reduce` keeps color and opacity fades, turns a page change into a cross-fade and
lands every other movement. Where this page says that something happens at once under reduced motion, that is the
`Remove` form; a movement does so under either form
([the rule](../Specs/UI/UI_ThemeAndTypography.md#reduced-motion)).

| Control | Configure and use |
| --- | --- |
| Panel | Own children with `AddChild<T>`; set explicit child bounds. Transfer ownership with `TakeChild(index)`, which clears host/parent links and leaves an empty slot while preserving inherited settings; `CompactChildren()` removes the empty slots in order once no index is held (indices after them shift), for a panel whose children are swapped for a long session. Check for an empty return before giving the child to `SetRoot` or `PageHost::SetPage`; interaction callbacks may cancel extraction. |
| PageHost | Transfer a root with `SetPage(unique_ptr<Control>, connectedAnimationKey)`; the host retains transition state. Advance animation through the containing host. With motion on, a page change shows the pages themselves: the outgoing page fades out from a snapshot taken at the transition's first frame, the incoming page fades and slides in live, and a control named by `connectedAnimationKey` in both pages flies from its old place to its new one, its old picture cross-fading into its new live paint. Snapshots take at most 16 MiB per PageHost (a larger page is painted live instead) and are reported in `EmbeddedStatistics::pageSnapshotBytes`; text in a transition is grayscale, as inside any Direct2D layer; a `SetPage` mid-flight continues from what is shown (at a reduced resolution on a view larger than the budget); the pages are hit again when the connected flight lands; a size, DPI or device change mid-flight lands the transition at once; a page change made while the control is not shown (hidden, or in an embedded view or a window that is hidden, also through an ancestor window, minimised or has its redraw off) lands at once, the page that leaves destroyed inside `SetPage`; reduced motion removes it, or, when the theme's `reducedMotionForm` is `MotionMode::Reduce`, turns it into a cross-fade of the two pages in place (140 ms, no slide, no connected flight) (Specs/UI/UI_ControlsAndLayout.md, "Page transitions"). `SetPage` returns nothing, and a page can be refused: when code of yours takes the `PageHost` out of its window or view after the new page was attached and before it is installed (in a page's or a child's detach, in the destructor of a page that was already leaving or was never painted, or in a focus, capture, tooltip or invalidation callback), even if it puts it back, the new page is detached and destroyed and the `PageHost` keeps the page it has, if one is left; `SetPage(nullptr)` is refused the same way: the page stays. A `PageHost` moved while the new page is attached takes that page with it, unless a page transition was running: the page is then refused. `GetPage()` tells which page is shown: do not use a pointer to the new page before you compared it. If a paint callback replaces the page, that frame is discarded and the next preparation applies its bounds before painting. The current page is part of the window like a Panel's children: its controls take focus with Tab, receive IME and TSF text input, and have UI Automation elements. |
| CardPanel | A Panel with themed card chrome; position child bounds in host DIPs, including the card's origin. |
| Label | Construct with text or call `SetText`; choose a font role for headings/body text. `SetTypographyOverride` opts into size (6–96 DIP, normalized to 1/64 DIP), weight (100–900) and character spacing (−4..16 DIP); invalid values leave the prior override unchanged and `nullopt` restores the role defaults. |
| Button | Construct with its caption; `SetOnClick` handles activation and `SetOnDropDownClick` handles split-button actions. `SetToggleState(std::optional<bool>)` opts into UI Automation TogglePattern, in place of Invoke, with consumer-owned state; a checked non-primary button persistently uses selection fill/text, including IconOnly. `SetThemePreview` optionally draws three theme swatches inside a normal Button and suppresses custom swatches in high contrast. `SetPrimary` separately controls primary visuals. `ThemePalette::primaryButtonFill` and `primaryButtonText` optionally set primary-button colors in normal themes; high contrast keeps the system selection pair. Hover, press, focus and the disclosure chevron move on shared motion tokens; under reduced motion the chevron lands at once, and hover, press and focus do too unless the theme selects `Reduce`, which keeps their fade; `DebugGetHoverAnimationProgress`, `DebugGetFocusAnimationProgress` and `DebugGetDisclosureAnimationProgress` remain as read-only probes that return the progress (0 to 1) the last tick showed and drive nothing. |
| Separator | Noninteractive horizontal or vertical divider; `SeparatorOrientation` selects its direction. It is catalogued and exposed to UI Automation as a separator, without focus or invoke behavior. |
| Toggle | Set initial state with `SetChecked`; handle user intent with `SetOnToggled(bool)`. The knob slides and the track changes colour as the state changes, and hover, press and focus move on shared motion tokens. |
| Checkbox | Uses toggle checked-state/event semantics with checkbox visuals. `SetMultiline(true)` wraps long captions; reserve 36 DIP horizontally for indicator/gaps and 6 DIP vertically around measured Body text. The check mark, the indicator fill and the indeterminate dash move as the state changes, and hover, press and focus move on shared motion tokens. |
| RadioButton | Configure selection state and `SetOnSelected`; use RadioButtons when selection is mutually exclusive. UI Automation exposes it as a RadioButton with SelectionItem (selected while checked) and, in a RadioButtons group, its place in the group (PositionInSet, SizeOfSet), and every change of choice, including `SetChecked` and `SetSelectedIndex`, raises its selection events. The selected dot grows in or out as the choice changes, and hover, press and focus move on shared motion tokens. |
| RadioButtons | Own a group of choices and handle `SetOnSelectionChanged(int)`. UI Automation exposes a Group with single optional Selection; its visible choices are fragment children and return this group as SelectionContainer. The Group Name prefers an explicit accessible name, then `SetHeader` text, then an associated mnemonic label. Changing the effective name raises a Name event; unchanged headers emit none. |
| ProgressBar | Set minimum, maximum and value. `SetIndeterminate(true)` sweeps a segment on host ticks. `SetAnimationPaused(true)` freezes its phase while retaining unknown-progress and enabled state; resume starts from that phase. Reduced motion rests it centered without ticks. A determinate value moves the fill to the new value instead of jumping. |
| PageIndicator | Set `SetPageCount` / `SetSelectedIndex` for a bottom strip of dots. `SetOnSelected` reports user clicks and Left/Right/Home/End. Hidden and not hittable when there are fewer than two pages. Strip height is `kStripHeightDip` (20). UI Automation exposes it as a Slider element whose RangeValue is the page, from 1 to the page count (SetValue chooses a page as the arrow keys do); give it an accessible name, such as the localized word for pages. The selected dot travels between pages and its focus ring fades. |
| ThroughputGraph | Feed timestamped samples through its public sample API; keep history within its configured limits. Use the rendering tests for populated series and bands. The newest value and the current-value marker move to their new place instead of jumping; `SetTransitionDuration` remains for source compatibility and has no effect. |
| Slider | Set range/value and handle `SetOnChange(SliderChange)` for preview, commit and cancel. Painted chrome is a 6 DIP track, a 24 DIP gray disc, and an accent inner thumb (14 DIP rest, 20 hover, 16 pressed); while a touch contact drags it, a 48 DIP translucent accent halo shows around the finger (an opaque ring in high contrast), clipped to Slider bounds and active ancestor/viewport/host clips. Give the control 48 DIP of cross-axis room to reveal the full halo and keep neighboring content outside its bounds; popup/menu overlays paint above it. Embedded hosts pass the contact's `PointerEvent::pointer` for it; a native window host reads its own touch and pen contacts, so two fingers drag two Sliders at once. Pointer hit testing stays within the declared control bounds; its unpainted 48 DIP band is clipped when the Slider is shorter. A press within 24 DIP of the thumb center drags, otherwise the track seeks. Capture keeps dragging outside the bounds; cancellation restores the starting value. Hover, press, keyboard steps and a press that jumps the thumb animate; a drag follows the pointer exactly from its first move; `SetValue` snaps a different value and leaves the value the slider already has (and its motion) unchanged. Non-finite ranges, values and steps are ignored. The thumb's hover, press, touch halo and focus ring and its value after a key, `RequestValue` or a press on the track move on shared motion tokens; `DebugGetHoverAnimationProgress` and `DebugGetPressAnimationProgress` remain as read-only probes that return the thumb's look the last tick showed and drive nothing. |
| Toolbar | Panel for command controls; populate buttons with labels, bounds and actions. |
| Tree | `SetTypographyOverride` optionally configures row size (6–96 DIP, normalized to 1/64 DIP) and regular/current weights (100–900); the focused current row uses the configured current weight. `nullopt` preserves role-default rendering. |
| MenuBar | Supply `MenuBarItem` records through `SetItems`; handle `SetOnOpenItem` and hover changes. Native menu operations require the HWND integration. While a bar item's menu runs in a modal `ContextMenu::Show`, a hover change calls `ContextMenu::PostMenuBarHover`, and the session's `switchRootFromMenuBarHover` returns the hovered item's menu. |
| TabControl | Add populated tab pages with `AddTab`; handle selection, close-request, closed and reorder callbacks as needed. Extract pages with `TakeTab(index)` or virtual `TakeChild(index)` so tab metadata and selection remain coherent. Check for an empty return before adopting the page elsewhere. UI Automation exposes it as a Tab element whose children are its tabs (TabItem elements with SelectionItem and their place among the visible tabs, the selected one its required single selection), and a focused tab control's focus is its selected tab. A selection, close-request or closed callback that throws is contained; a close request that fails keeps the tab. The selected tab's chrome moves between tabs, its focus ring fades, and a page change cross-fades the content area (the selection and the page change at once; all of it at once under reduced motion, except that with the theme's `reducedMotionForm` set to `MotionMode::Reduce` the focus ring still fades, in about 220 ms, and the content area still cross-fades, in 140 ms; the page at once too, with no picture, while the control is not shown). With `SetTabReorderingEnabled(true)` a tab is dragged to a new place: a lifted picture of the tab follows the pointer along the strip while its slot shows a gap, the strip previews the order, the tabs it passes glide to their new places, the order changes once at the drop, the reorder callback then runs once with the starting and the final index, and Escape puts the tab back; the picture then travels to the tab's slot (at once under reduced motion). While it is on, a tab added, removed, hidden, shown, retitled or made closable or not during a press on a tab ends that press or drag; a new tooltip or a selection set by the application does not. The same setting lets Ctrl+Shift+Left and Ctrl+Shift+Right move the selected tab one place (mirrored in right-to-left), with the same callback once per press. Hidden tabs are passed over; at the strip's ends, and while a tab is dragged, the keys do nothing. The two tabs glide to their places, or are there at once under reduced motion and when the strip scrolls to show the moved tab. |
| ColorSwatch | Configure the displayed color and handle `SetOnClick` to launch your color selection flow. Hover, press and its focus border and ring move on shared motion tokens. |
| RichTextEditor | Bounded Unicode editor with v0 formatting by default. Use `SetText`, source `SetSelection`, `SetViewMode`, `SetReadOnly`, source transactions and undo/redo. Opt into lossless CommonMark/GFM analysis with `SetMarkdownAnalysisProfile`; add `SetMarkdownRenderingEnabled(true)` for the semantic native rendering preview. `ExecuteMarkdownCommand` / `ApplyMarkdownCommand` provide source-exact lists, headings, styles, inert links, tasks and tables with atomic history. Enter/Tab, Ctrl+B/I and task release share that API. Measured hanging marker columns, inert underlined links and the balanced native HTML subset share native geometry; unsupported markup keeps a literal leaf. Source caret sites distinguish empty/trailing/container-only lines and empty/padded cells without virtual ACPs. Semantic style/structure UIA adds typed source attributes, Format units, children, table/header patterns and task actions; the bounded M4 implementation is functionally qualified (physical/platform/performance gates remain open). Shared native/embedded source TSF/IME and Document/Text/Text2/TextEdit UIA adapters are implemented; real IME/AT qualification remains pending. Explicit document location makes pasted image and file-link destinations document-relative; mixed file lists preserve order and one undo boundary; caller-owned workers publish immutable raster images and opt-in bounded SVG resources with source/UIA alternatives and bounded native/embedded preparation. See [rich text](rich-text.md). |
| TextField | Set text/editing options; handle `SetOnTextChanged`, `SetOnSubmitted` and `SetOnBlur`. The focused caret blinks at the user's caret blink time until the caret timeout; a read-only field shows it steady, as does reduced motion. On an embedded view a blink repaints only the pixels of the caret, not the field. `SetFontRole` selects a shared host typography role (Body by default) for measurement, paint, caret/hit-test geometry and text-input services; changing it preserves text, selection, history and active input composition while invalidating shaped-layout state. Full IME/native text behavior needs the appropriate host bridge. `SetInputScope(TextInputScope::Number)` or `TextInputScope::Url` tells text services (TSF input scope) what the field expects so a touch keyboard or IME can pick a matching layout; a masked field always reports a password scope. A multiline field draws its caret only inside its text viewport: on a partly visible line it is cut at the viewport's edge, and scrolled out of view it is not drawn. Its painted text, selection, caret and hit-testing all wrap at the text viewport's own width, so they break lines identically at fractional scales such as 125% and 150%. It lays its text out once per change of text, width or typography and reuses that layout for painting, the caret, hit-testing, wheel scrolling and paging, so an idle caret, a partial wheel notch or PageDown in a long document lays nothing out again. Its UI Automation Name comes from `SetAccessibleName` or an associated label and is otherwise empty; the text is its Value and Text, never its Name. Ctrl+Z and Ctrl+Y undo and redo up to the 64 newest edits (a typing, Backspace or Delete run is one edit, and so is an IME commit); each kept edit holds only the text it replaced, at most 4 MiB per field with the oldest edits dropped first, and `SetText` clears the history. |
| ComboBox | Supply `Item` records with `SetItems`; use `SetOnSelectionChanged`, text/submission callbacks and popup requests for editable selection. For touch, call `SetMinimumPopupItemHeight(48.0f)`; the gallery Modern open variant uses it. Like TextField, its UI Automation Name comes from `SetAccessibleName` or an associated label and is otherwise empty; the displayed text is its Value. An editable ComboBox has the same undo and redo history as TextField, with each typed character one edit. |
| TagPicker | Call `SetOptions(allLabel, values)`, `SetSelectedValues` and `SetOnSelectionChanged` for multiple named choices. |
| StatusStrip | Use `SetText` for one value or `SetSections` and `SetSectionText` for multiple aligned status values. A section with `leadingEllipsis` keeps the end of a long value after `...` and never starts that tail inside a grapheme cluster (a combining sequence or an emoji ZWJ sequence). |
| PopupLayer | A Panel for overlay content; populate real children and control its visibility/lifetime with the owning host. |
| StackPanel | Set orientation, gap and padding; call `SetChildExtent` for every child and `ApplyLayout` after content or bounds changes. `SetLayoutTransitionEnabled(true)` (off by default) glides the children a layout moved from where they were drawn, fades in added ones and fades out a child taken out (`TakeChild`) where it was drawn, from a short-lived picture made in that call; input and UI Automation use the final layout at once. |
| FlexPanel | Opt into intrinsic row/column layout with `SetOrientation`, `SetGap`, `SetPadding`, `SetWrap` and `SetChildOptions`. Measure supported leaves or provide `explicitSizeDip` for a custom control. `ApplyLayout(host)` reports overflow without shrinking declared minima. `SetLayoutTransitionEnabled(true)` (off by default) glides the children a layout moved (also to the next line when wrapping) as `StackPanel` does. |
| FormPanel | Create fields with unique IDs through `AddField`; choose one/two columns and `LabelPlacement::Above`/`Beside`. Shared label widths and wrapped descriptions/errors are measured during preparation. Keep footer actions outside the form body. `SetLayoutTransitionEnabled(true)` (off by default) glides the fields a layout moved (the ones below a field that grows) as `StackPanel` does. |
| FormField | Own one stable editor through `AddEditor<T>`, supply a label and description, and present required/error state through `SetRequired` and `SetValidation`. `NumericStepper::Field()` receives editor UIA metadata. Product values, validation, Apply and Cancel belong to the application. A new error is not announced on its own: raise `RaiseWindowHostAccessibilityNotification` when it should be spoken. |
| ScrollPanel | Own a content tree, set the content extent, and handle `SetOnScrollChanged` if needed. It clips and translates pointer coordinates into content space. A child scrolled entirely out of its viewport stays a UIA element and reports `IsOffscreen` with an empty `BoundingRectangle`. |
| TooltipLayer | Usually managed through `ControlHost::SetTooltip`, `SetTooltipDelayed`, hide-delay and `ClearTooltip`; delayed behavior needs host ticks, which the host schedules only at the show and hide deadlines (the user's mouse hover time, then 5 seconds), never every frame between them. The host's own tooltip fades in at the show and out at the hide (`curve.fade`, 140 ms, a frame each while it moves); `HasTooltip` and `GetTooltipText` change at once, and under reduced motion the picture shows and goes at once (with `reducedMotionForm` set to `Reduce` it still fades). Calling `SetTooltipDelayed` again with the same text while the tooltip waits for its show delay only moves its origin: it returns false and repaints nothing, and the tooltip appears at the last origin. A layer placed in a control tree repaints its tooltip itself: each of its methods that changes what it draws (`SetTooltip`, `SetTooltipDelayed`, `Clear`, `Inspect` and its scroll, a hide at its deadline) repaints the whole view (the tooltip is drawn at its origin, anywhere in the view), and one that changes nothing it draws asks for no frame. It asks its host for its show and hide deadlines itself, and stays visible, painting nothing, while a delayed show waits (the host ticks no hidden control). It does not fade: it shows and hides at once. |
| Tree | Supply a borrowed `ITreeModel`, optional `ITreeDelegate`, then `NotifyDataChanged` when data changes; rows you insert or remove above the viewport leave the rows in view where they were (unless the first of them is gone or the list is still moving from a wheel, fling or pan). Use stable IDs for selection/expansion. `SetInvokeOnSingleClick(true)` invokes a row on a matching pointer release; the expander remains an expand/collapse action, Enter invokes the focused row, Space does not invoke in this mode, and a double-click does not invoke an already-clicked leaf twice. `iconText` in the private-use range uses the icon font; letters and symbols keep the UI font. A row's tooltip appears where the pointer entered the row and stays there while the pointer moves within that row. `SetReorderEnabled` reports one `OnTreeReorder` per row drag (never into the row's own subtree); the tree does not move your model, and a keyboard reorder command is yours to provide. The rows in view glide to their new places when you publish the move with `NotifyDataChanged` inside `OnTreeReorder`, before the tree's next paint, in one notification or several; a move published after that paint is drawn at once. A move published that way does not take the view with the dropped rows either: when the first row in view is the pressed row, a row under it or, the pressed row being one of several selected, another selected row, the scroll position stays and the rows after them close the gap. A touch drag pans the tree and never reorders rows; a pen reorders only with its barrel button pressed or inverted (otherwise it pans). `SetMultiSelectEnabled(true)` (off by default, which keeps the single selection exactly as it was) selects several items: click selects one and sets the anchor, Ctrl+click toggles, Shift+click (or Shift with a movement key) selects the visible range from the anchor, Ctrl with a movement key moves the focus alone, Ctrl+Space toggles the focused item and Ctrl+A selects every visible row. A wheel notch scrolls the lines per notch the user chose in the mouse settings (a page for "one screen at a time"). `GetSelectedItemIds` lists the selection in visible order (`GetSelectedItemId` reports the primary selected member, while `GetFocusedItemId` reports the focused row, which `SetFocusedItemId` moves silently and a focus-only move reports through `OnTreeFocusedItemChanged`), `OnTreeSelectionSetChanged` reports each change of the set once, and the selection survives `NotifyDataChanged` except for rows that are no longer visible (removed, or hidden by a collapse). A drag of a selected row reports that row alone and leaves the selection intact, so your `OnTreeReorder` may move every id in `GetSelectedItemIds` when the source is one of them. UI Automation reports `CanSelectMultiple`, and every change of the selection, single or multiple and from a gesture or your silent setters, raises its [selection events](../Specs/UI/UI_InputAndAccessibility.md#selection-events) to screen readers: `ElementSelected` for an item that became the selection, `ElementAddedToSelection`/`ElementRemovedFromSelection` otherwise, with each item's `IsSelected` change, and one `Selection_Invalidated` past 20 items or for an item that left the tree, unless one item became the whole selection, whose `ElementSelected` says the others left. An item that expands or collapses raises its `ExpandCollapseState` change, and the rows it shows or hides change the structure. |
| Grid | Supply a borrowed `IGridModel` and optional `IGridDelegate`; configure columns, row height and selection. Call `NotifyDataChanged` after model changes: the grid reads the groups and column descriptions once per notification and paints, hit-tests and moves the keys from that copy, so a change to rows, groups, a collapsed state or a column that you do not publish shows only at the next notification (a group toggle from the grid's own `OnGridGroupToggled` is read again either way; see [Grid data caches](../Specs/UI/UI_ControlsAndLayout.md#grid-data-caches)). A change of the selected rows (a click, the keys, Ctrl+A, UI Automation, or `GetSelectionModel()` changes you publish with `NotifyDataChanged` or `RefreshAccessibilitySnapshot`) raises the [selection events](../Specs/UI/UI_InputAndAccessibility.md#selection-events) from the rows, as a tree's items do. A selection you publish that way leaves the focus as it is, and with no row focused the keys start from its last row; `SetSelectedRowIds` selects rows silently and focuses the last one. The focused row is separate from the selection: `GetFocusedRowId` reads it, `SetFocusedRowId` moves it silently, and `RequestFocusRow` / `RequestFocusCell` move it as a key does and report `OnGridFocusedRowChanged`, keeping the selection (`RequestFocusCell` also makes its column current). The focused row draws its own focus ring during keyboard use, Ctrl with a movement key moves only the focus, and Ctrl+Left/Right choose the current column. Ctrl+Shift+click (or Ctrl+Shift with a movement key) adds the visible rows from the anchor to the row to the selection, skipping collapsed groups, and keeps the anchor, as Windows lists do. A wheel notch scrolls the lines per notch the user chose in the mouse settings (a page for "one screen at a time"), and precision-touchpad deltas add up exactly instead of being lost or rounded to a row. The grid binds no key to full-value inspection (F1 stays your Help): offer an Inspect command, for example in your `OnGridContextMenu`, that calls `InspectFocusedCell`, and show it when `IsFocusedCellClipped` is true. A touch double-tap activates a row, as a double-click does. Ctrl+C copies the selected visible rows in model order, their cells in display order, as tab-separated text with CRLF between rows; a field holding a quote, a tab or a line break is enclosed in quotes, its quotes doubled. Ctrl+C with nothing selected is left to you. UI Automation exposes GridPattern row/column counts and `GetItem` for any valid row and displayed column; column numbers, a row's cells and the column headers follow the display order after a reorder, every column has a header element, and rows and cells have ScrollItem (an action on a cell scrolls it into view first). It reads an uncached offscreen row without scrolling, selecting or focusing; visible rows, up to 256 selected offscreen rows, and the 16 most recently materialized offscreen rows are available from immutable snapshots. An evicted cell provider or a removed row returns `UIA_E_ELEMENTNOTAVAILABLE`. `SetLayoutTransitionEnabled(true)` (off by default) glides the rows in view from where they were drawn to their new places after `NotifyDataChanged` (a sort, an insert, a removal; rows are matched by `GetStableRowId`, so give your rows stable ids); input, selection, focus and UI Automation use the new places at once, and a scroll, a resize or reduced motion draws the change at once ([Grid rows](../Specs/UI/UI_ControlsAndLayout.md#layout-transitions)). What it costs: each frame of a glide asks the model again for the rows in view (their cells, ids and styles) and allocates nothing, and where the rows cover more than half of the view the whole view is repainted at each of them; leave it off for a model whose cells are slow to answer. A class derived from `Grid` does not declare its glide frames to UI Automation (its own paint may draw what UI Automation reads), so while a UI Automation client listens each of its glide frames may be followed by a whole publication. A painting grid keeps, for each single-line cell its last paint drew, the glyph runs of its text (a few hundred bytes) instead of a text layout (about 18 KB), and draws the same pixels; a cell in a colour font, an underlined one and a multiline one keep their layouts (see [Grid cell glyph runs](../Specs/Core/Core_PerformanceAndResources.md#grid-cell-glyph-runs)). |
| Splitter | Size it over both panes, choose `SetOrientation`, set the pane minimums and `SetPosition`, then place your pane controls from `GetFirstPaneBounds` / `GetSecondPaneBounds` inside `SetOnChange(SplitterChange)` (preview while dragging, commit on release or keyboard, cancel on Escape or capture loss). Only the separator plus 2 DIP is hittable; the position you persist is your state. In an EmbeddedHost apply the pane bounds on your next Prepare rather than inside the callback, or the bounds change cancels the drag on the next pointer event. Hover, the drag grip and the focus ring move on shared motion tokens, and a subtle separator's handle fades in. |
| NumericStepper | Set range, `SetStep` / `SetLargeStep`, `SetDecimals`, an optional `SetLabel` / `SetUnit` with widths, and handle `SetOnChange(NumericStepperChange)`: typing previews, Enter, focus loss, the buttons and Up/Down (Shift: large step) commit, Escape cancels, and an edit whose text no longer parses reverts with a cancel. `SetValue` is silent outside an edit; an equal binding echo preserves the draft, while a different external value cancels an outstanding preview before replacing it. Cancellation callbacks may publish a newer value or retire the control. The step buttons are named "Increase" / "Decrease" for UI Automation; supply localized names with `SetStepButtonNames`. Preferred height is `kDefaultHeightDip` (32). Its field reports a number input scope to text services. The step buttons' hover and press move on shared motion tokens. |
| ColorPicker | Size it to `kDefaultWidthDip` x `kDefaultHeightDip` (316 x 236), supply captions through `SetLabels`, open it with `SetColor` and handle `SetOnChange(ColorPickerChange)`. Feed eyedropper results through `SampleColor`; OK or Enter commit, Cancel or Escape restore the current color. For translated captions set `Labels::channelLabelWidthDip`, `hexLabelWidthDip` and `swatchWidthDip` (up to 4,096 DIPs; widen the picker for wider swatches), and name the channel step buttons with `Labels::increaseRed` … `decreaseBlue` (whole phrases). Its focus ring fades on a shared motion token. |
| Expander | A section header that reveals and hides one content child. Construct it with the title, add the content with `SetContent<T>`, set `SetContentHeight` (or let the Expander measure the content at its width when it expands and when you ask `GetLayoutHeight`, in a StackPanel too), and handle `SetOnExpandedChanged(bool)`. In a StackPanel give the stack `GetLayoutHeight()` from that callback and call `ApplyLayout`; turn the panel's `SetLayoutTransitionEnabled` on so the siblings below glide. An expand always moves; a collapse moves only when the Expander's direct parent is a StackPanel, FlexPanel or FormPanel with the transition on (`stack->SetLayoutTransitionEnabled(true);`), and lands at once elsewhere, where the siblings below would cover the fading content. `SetExpanded` changes the state without a callback; with `SetCallerAcknowledged(true)` a click, a key or UI Automation only asks, and the state changes when you call `SetExpanded`. The content is the one child: give it with `SetContent` only (a child added through the `Panel` base is owned, and hidden when the Expander takes a content, joins a host or toggles). Collapsed content is hidden by the Expander (do not set its visibility yourself) and costs nothing; focus in it moves to the header when it collapses. Enter and Space toggle at the key press, as a Toggle; a key pressed with Alt is left to the system (Alt+Space opens the window menu). The reveal moves on `spring.spatial` and lands at once under reduced motion. |

## Prepared Tree accessibility

For large Tree models, optionally return already prepared immutable rows from
`ITreeModel::CapturePreparedAccessibilityRows()`. This keeps complete offscreen names available while a changed
accessibility snapshot retains one source instead of copying every label. The default null result preserves the
existing model path. Keep the source's ordered IDs, text, depth, child presence, expansion state and badge status coherent;
publish a new shared source when any of those change. Selection does not require a new source. Its borrowed text
and optional borrowed badge status must remain valid through retained foreign readers, and the consumer owns
preparation, admission and final destruction. Badge status is exposed as the TreeItem `ItemStatus`; row `Name`
remains its text. Prepared sources publish a changed status by publishing their normal new immutable source and
calling `NotifyDataChanged`. A model whose rows load later writes their state into the source itself: see "Tree rows
that load later".

For a legacy mutable model, update a visible row's badge text/tone/dot and call
`NotifyItemPresentationChanged(itemId)`. This narrow path refreshes badge/tooltip measurements, paint and UIA
`ItemStatus` without reconciling selection, focus, order or scroll. Keep IDs, order, row text, depth, child/expanded
state and visible membership unchanged. The call returns false without publication for a missing/nonvisible row or
a model supplying prepared rows; use `NotifyDataChanged` when row semantics or topology change. See the
[Tree usage and lifetime contract](../Specs/DesignSystem/components/Tree/README.md#optional-prepared-accessibility-rows)
and [library qualification](../Measurements/PreparedTreeAccessibility/2026-10-06/README.md).

## Tree item lookup

A Tree finds the row of an item id (the focused item on every key, the selected and focused items after
`NotifyDataChanged`, the item it toggles) through `ITreeModel::FindVisibleItemById`. Override it when your model can
answer without reading rows, as a model that computes rows from an index can: the Tree then uses your answer and keeps
nothing per row. A model that keeps the default (which reads every row up to the match) is answered from the Tree's own
id index, 12 bytes per visible row, built by reading every row once after each change of the visible rows. That index
relies on the rule every Tree model already follows: publish each change of the visible rows with `NotifyDataChanged`
before the Tree next receives input. Expansion and collapse the Tree requested through `OnTreeToggleExpanded`, and a
drop reported through `OnTreeReorder`, are seen by the Tree itself. In tests, `Tree::DebugSetIdLookup(Tree::DebugIdLookup::Verified)`
compares every index answer with your model's and counts differences (`Tree::DebugGetIdLookupMismatchCount`). See the
[Tree contract](../Specs/UI/UI_ControlsAndLayout.md#tree-item-lookup-and-model-notifications).

Use `SetAccessibleInvokeResult` for an accessible action that can fail, returning its HRESULT to UI Automation.
The existing `SetAccessibleInvoke` wraps a successful void callback. Both setters replace the same retained
callable, preserving mutable state and allowing the callback to replace or retire its owner safely.

Read [intrinsic layout and forms](layout.md) for measurement, bounded work, explicit custom-control fallback,
failure handling, accessibility and a compilable construction example.

## Described native menu entries

Described menus support `MenuFlyoutItem::secondaryText` for Standard, Toggle, Radio and Info entries.
The [menu description plan](../Specs/Plans/Done/MenuDescriptions_2026-09-21.md) keeps consumer qualification open.
The primary label and secondary field wrap independently at the available width; the row grows,
and a constrained menu scrolls. Secondary text is literal Unicode. Primary text keeps existing
mnemonic rules: double an ampersand to display it literally. Do not use the shortcut column for
parent locations or other descriptive text.

UIA names an entry with its decoded primary label, or with `accessibleName` when you supply one, and exposes the
secondary text as its HelpText; a name that repeats the secondary text is spoken twice. Every entry
of every menu popup (root or submenu, described or not) is a UIA element: MenuItem/Invoke for commands and the
acknowledged checked state, and a row scrolled out of view reports `IsOffscreen` until UIA focus scrolls it in.
A menu opened by the pointer starts without a keyboard selection. Command IDs remain
the selection authority; repeated primary labels are supported. Description layout is prepared on
open/DPI reflow and reused during paint. Queued invocations expire with that popup instance. The elements cost
memory and time in every menu, screen reader or not, and more in a long menu: see the
[measurement](../Measurements/PlainMenuUia/2026-10-02/README.md).
A described row holds one native text layout for both fields (the label, a spacer paragraph and the
description), which costs one layout's shaping storage where two layouts cost two; the description starts a fixed
gap below the label as before. Commands and accessible names stay independent of it, and scrollbar/DPI reflow
preserves each row's final available width.
If one optional description layout fails while the primary label remains renderable, that row falls
back to ordinary primary-label rendering; its command ID, accessible name and secondary HelpText
remain intact. Shared font/resource errors or later scrollbar-width/DPI reflow failures can still
close the menu when preparation cannot complete.

`ContextMenuSessionCallbacks::flowDirection` defaults to left-to-right. Right-to-left sessions place
the icon, label, shortcut and submenu indicator in mirrored columns, shape text right-to-left without
reversing glyph strings, open submenus to the left when space permits, and map horizontal arrow and
slider navigation to the reading direction. Mnemonics are matched from Unicode character messages
after the active keyboard layout translates the key; explicit ampersand markers take priority, and
repeated matches cycle through the rows. A slider row's mnemonic selects the slider, and AltGr keeps the menu open
so an AltGr character can be a mnemonic. High-contrast selected rows use the selection
foreground/background pair; disabled text uses opaque system GrayText.

Normal dismissal delivers the completion callback and restores the prior owner control as applicable.
If the process/thread exits with an asynchronous menu still open, controller teardown releases its
capture and windows without invoking application completion callbacks or re-entering finalization.
A described menu's layouts and accessibility proxies exist only while it is open; closing returns them.

When the keyboard opens or switches a popup, a stationary pointer preserves keyboard selection;
moving it transfers selection to the hovered row. While any menu is open the arrow cursor shows over its popups, whatever cursor the window had set. Outside them a
window of the menu's thread chooses its own cursor through its usual `WM_SETCURSOR` handling, and chooses again as
soon as the menu closes; other threads' windows show the arrow.

```cpp
DxUi::MenuFlyoutItem item;
item.kind = DxUi::MenuItemKind::Radio;
item.text = L"Archives familiales";
item.secondaryText = L"D:\\Photographies\\Exposition annuelle"; // UIA HelpText; the name stays the label
item.commandId = 42;
```

Existing one-line entries keep their layout. Header, Separator and Slider descriptions are not
supported. This native popup capability adds no new catalog control or embedded popup window.
Application destination eligibility, path formatting and final platform/AT adoption remain consumer work.
The [original menu measurements](../Measurements/MenuDescriptions/2026-09-21/README.md)
separate open-menu layout/accessibility cost and screenshot buffers. The
[30 September paired follow-up](../Measurements/MenuDescriptions/2026-09-30/paired-local/README.md)
resolved the repeated common-scene memory flag and removed its waiver. The
[performance contract](../Specs/Core/Core_PerformanceAndResources.md#described-menu-clean-private-memory)
records that evidence and the separately accepted cost of plain-menu accessibility. Consumer platform/input/AT
qualification remains open in the menu description plan.

## Popup backdrops

With a translucent overlay material (`OverlayMaterial::Mica`, `MicaAlt` or `Acrylic`), a `ComboBox` list and a native
menu popup show a blurred view of what lies behind them, as it is now. A `ComboBox` list blurs the view's own surface
while it paints, so content that changes behind an open list (an animation, a value your application updates) shows
through it in the same frame. A context menu or `MenuBar` popup window takes DWM's transient backdrop with small
rounded corners: DWM draws its blur, border and shadow, which follow the theme's light or dark mode, and a menu for
which DWM refuses any part of this draws the `Solid` material instead. DxUi reads no screen pixels: a backdrop never
shows anything from outside the view, such as the desktop behind the window. High Contrast, and an overlay whose blur
cannot be made in a paint, draw the solid themed fill. The `Solid` material (the default) shows no backdrop. The
[contract](../Specs/Core/Core_PerformanceAndResources.md#overlay-backdrops) states the memory the blur keeps and when
it is given back.

## Transform, opacity and clip

Any control can be turned, scaled, faded or clipped without changing its layout (`DXUI_HAS_RENDER_EFFECTS`):

```cpp
card->SetRenderTransform(D2D1::Matrix3x2F::Rotation(-8.0f), DxUi::PropertyMotion::SpringControl);
card->SetOpacity(0.5f, DxUi::PropertyMotion::CurveFade);
card->SetClip(D2D1::RoundedRect(D2D1::RectF(0, 0, 240, 160), 12.0f, 12.0f));
```

The transform turns the control and everything inside it about the centre of its bounds. The clip is in the control's
own coordinates (0, 0 is its top-left corner) and turns with it. With `PropertyMotion::Immediate` (the default) a value
is taken at once; the other motions animate it, and land at once when the user asks for reduced motion (under `Reduce` the opacity still fades). `GetOpacity`,
`GetRenderTransform` and `GetClip` return the value you set, even while it is still animating.

A faded control is drawn as one group, so overlapping parts (a fill under a border and text) do not show through each
other. At opacity 0 nothing of the control is drawn, but it can still be clicked; hide it with `SetVisible(false)` when
it must not be. A `PopupLayer` inside a faded or clipped control is the exception: its content is drawn above everything,
turned with the control but neither faded nor clipped by it. Clicks, hover and UI Automation follow the transform and the clip, and screen readers get the box around the
turned control. The position a control receives in its pointer events, the caret and IME position of a text field,
tooltips, `ComboBox` popups and context menus follow the transform, also for controls inside a `ScrollPanel`. When an
effect moves a control under a mouse that is not moving, hover follows it at the next frame (only the mouse, and not
while a button is held), and the mouse cursor is the one the control gives where it is drawn. Limit: under a rotation or a
skew, the library's axis-aligned clips (a `ScrollPanel` viewport, the text editors, `Grid`, `Tree`, and an effect's
rectangle clip when no geometry is made for it) clip to the box around the turned rectangle, and a caret or popup anchor
is the box around the turned rectangle; clipping containers under a rotation or a skew are not supported in this
version. The [contract](../Specs/UI/UI_ControlsAndLayout.md#render-effects) has the details.

## Scrolling

`ScrollPanel`, `Grid`, `Tree` and `RichTextEditor` glide a whole wheel notch to its place on a spring over the next
frames, by the lines per notch the user chose in the mouse settings; notches turned in a row add up exactly. A
precision touchpad's fraction of a notch moves the content at once. A touch contact, or a pen without its barrel
button, pans `ScrollPanel`, `Grid` and `Tree` once it moves 8 DIP along a scrollable axis, flings when it lifts and
shows a rubber band past an end that springs back; a child that keeps its own drag (a `Slider` along its axis, a
`Splitter`, text a pen selects) keeps it. `Grid` and `Tree` press a touch row at its release, so a pan selects nothing.
A mouse press, a scroll bar press or a key the list handles stops the motion. Under reduced motion every scroll is
immediate.

What your code sees: `ScrollPanel::GetScrollOffset`, its callback and `GridVisibleWorkMetrics` move over those frames
and stay inside the range while the rubber band shows, so code that reads an offset right after a wheel event reads
where the content was. A `ScrollPanel` draws its content on whole device pixels: under the offset rounded to the
nearest device pixel (up to half a pixel from `GetScrollOffset`), which clicks, popups and UI Automation also use. If you derive from `ScrollPanel` and override `Tick`, call the base class's `Tick`
(`ScrollPanel::Tick` or `Panel::Tick`): the motion advances there, and without it a notch, a fling or a bounce never
moves the content. `Grid` and `Tree` keep their offsets in `double` (`GridVisibleWorkMetrics::verticalScrollOffsetDip`)
and fade content scrolled past their top and bottom edges over `ThemePalette::scrollEdgeFadeDip` (16 DIP; 0 turns the
fades off, and High Contrast paints none). In an embedded view, give each pointer sample its time in
`PointerEvent::pointer.timeUs` so the fling's speed is right (see [hosting](hosting.md#input-dpi-and-animation)). The
[scrolling feel contract](../Specs/UI/UI_InputAndAccessibility.md#scrolling-feel) has the details.

## Grid rows that load later

A `Grid` model whose rows arrive later (from a file, a database or the network) can say which rows it has
(`DXUI_HAS_ASYNC_MODELS`). Derive the model from `IGridRowAvailability` as well as `IGridModel`; the grid finds it when
you call `SetModel`. Ids, counts, groups and columns are read as always, so selection, focus, keys and hit testing work
on every row; the content (`GetCellData`, `GetRowStyle`) of a row that is not Ready is never read. Such a row draws its
fill, selection, hover and focus. A Pending row shows a placeholder bar in each cell once it has waited 150 ms, and its
bars pulse slowly (20 small repaints of those rows a second while they show, none under reduced motion). A Failed row
shows its failed-state text at once, across the row in the error colour (the row's own text when it is selected), and
never pulses. A row that is not Ready shows a hover change at once; a Ready row's hover fill fades in and out over about
220 ms (at once under reduced motion unless the theme selects `Reduce`), and each frame of the fade reads the content of the fading rows again, as a repaint
of those rows does. A selection change fades the look of each Ready row in view whose selection changed over about 220 ms
the same way: the change itself reads each Ready row's id around the view once (`GetStableRowId`, no cell, never a
row that is not Ready), and each frame of the fade reads the content of the fading rows again.

```cpp
class FileRows final : public DxUi::IGridModel, public DxUi::IGridRowAvailability
{
public:
    // ... your IGridModel overrides ...
    DxUi::ModelRowRun GetRowRun(size_t firstRow, size_t maxCount) const noexcept override
    {
        // The state of firstRow and how many rows after it share that state (1 to maxCount).
        return {_loaded.Has(firstRow) ? DxUi::ModelRowState::Ready : DxUi::ModelRowState::Pending,
                _loaded.RunLength(firstRow, maxCount)};
    }
    void RequestRows(size_t firstRow, size_t count, uint64_t generation) noexcept override
    {
        // Replaces every earlier request; count 0 wants nothing. Return at once and answer later.
        _loader.Want(firstRow, count, generation);
    }
};

// Later, on the UI thread, when rows have arrived (or failed):
grid.NotifyRowStatesChanged(firstRow, count, generation);
```

The grid asks for the rows in view with one viewport of overscan on each side, waits until a fast scroll has rested 50
ms, and sends an empty request when it is hidden. A request is one range of your model's rows, from the first row in
view to the last: when a collapsed group lies between two groups in view, its rows are inside the range although none
is shown, so a request can be far larger than the view (three groups, the middle one collapsed with 50,000 rows, the
view on the end of the first and the start of the third: about 50,000 rows are asked). Load a large request in the
order you like and answer in several calls; the grid does not ask again for a pending row inside its latest request.
A control that leaves its host, moves to another host or is torn down with its host calls nothing on your model, which
may already be gone, and asks again when it is painted in a host: a model that should stop loading when the control
goes away is told so by your application. Answer with the generation of the grid's latest
request, which `GetRowRequestGeneration()` gives (it moves with every `SetModel` and published data change): an answer
to an older request after the data changed, from another thread or for a model that is not an `IGridRowAvailability`
returns false and does nothing, and the rows stay drawn as placeholders. `GetRowRun` and `RequestRows` run on the UI
thread and must not block, throw or call back into the grid. A row you report Ready must stay readable until control
returns to your message loop or you publish a change.

While a row is pending a press selects and focuses it, a double-click activates it, its checkboxes do not toggle, it
shows no tooltip, and Ctrl+C with a pending row selected is left unhandled. Screen readers hear the pending-state text
for it, "Loading" by default; translate it with `SetPendingStateText`. A failed row shows and says its own text,
"Unavailable" by default; translate it with `SetFailedStateText`. Only the focused row announces its changes of state, by its name
alone: its arrival, its failure, and a ready row that goes back to pending or fails, since its name says what the
screen shows. See the
[contract](../Specs/UI/UI_ControlsAndLayout.md#grid-asynchronous-rows).

### Tree rows that load later

A `Tree` model can do the same (`DXUI_HAS_ASYNC_TREE_ROWS`): derive it from `ITreeRowAvailability` as well as
`ITreeModel`. Rows are addressed by visible index, as `GetVisibleItem` addresses them. A row you report Pending or
Failed is still read with `GetVisibleItem` for its id, parent, depth and expansion, so it is hit, selected, focused,
navigated, expanded and reordered as any row; its text, icon, badge and tooltip are ignored and may be left empty, and
the tree draws a pulsing placeholder in its text's place for a Pending row, and the failed-state text, in the error
colour, for a Failed row. Hovering it shows no tooltip, type-ahead skips it, and screen
readers hear `Tree::SetPendingStateText` ("Loading") or `SetFailedStateText` ("Unavailable"); only the focused row
announces its changes of state, once, by its name: its arrival, its failure, and a ready row that goes back to pending
or fails. Answer the tree's `RequestRows` with
`Tree::NotifyRowStatesChanged(firstVisibleIndex, count, generation)`, under the same rules as the grid's: answer with
the generation of the tree's latest request, which `Tree::GetRowRequestGeneration()` gives. The tree sends one empty
request when it is hidden and calls nothing on your model when it leaves its host, as the grid does. Its requests
count visible rows, so the children of a collapsed node are never inside one.

If your model also returns prepared accessibility rows (`CapturePreparedAccessibilityRows()`, see "Prepared Tree
accessibility"), screen readers hear exactly what that source holds: the tree adds no "Loading" or "Unavailable" text to
it and does not announce a row's change of state. Write the state into the prepared row yourself, as its text or as its
badge text (read as the item's status), and publish a new source when a row's state changes, before you call
`NotifyRowStatesChanged`.

When the user expands a node whose children you do not have yet, publish one child row of your own, report it Pending,
and replace it with the children (and `NotifyDataChanged`) when they arrive: the tree draws it as a placeholder and keeps
the focus, the selection and the rows in view by id across the replacement.

## Editable values

```cpp
auto* slider = root->AddChild<DxUi::Slider>();
slider->SetMinimum(0);
slider->SetMaximum(100);
slider->SetValue(65);
slider->SetOnChange([&model](DxUi::SliderChange change) {
    model.preview = change.value;
    if (change.phase == DxUi::SliderChangePhase::Commit) {
        model.Commit(change.value);
    }
    // Cancel carries the restored value; update the displayed draft without committing it.
});
```

Keep preview separate from durable application commands. An asynchronous backend acknowledgement is separate from
local intent. Keep model/callback captures alive, and do not reuse borrowed control pointers after root replacement.
`SetValue` with the value the slider already has does nothing, so echoing the value back from the change handler keeps
the thumb's motion; a different value snaps. This is a change: the same value used to stop a pending thumb animation,
and no public call stops a running thumb motion in this version.
The [embedded scene](../Samples/EmbeddedControls/EmbeddedScene.h) is a complete typed event example;
[embedded tests](../Tests/Embedded/Embedded.Tests.Embedded.cpp) cover drag cancellation and root changes during callbacks.

## Layout and data-backed controls

For a localized action group, measure each label with the current host font, add the desired padding
and minimum target size, then call `ArrangeMeasuredActions` with those sizes, available DIP width,
horizontal/vertical gaps and caller-owned output rectangles. The helper allocates nothing, preserves
input order, wraps whole actions and returns total height/row count. It supports right-to-left flow.
An omitted `{0,0}` size produces an empty rectangle without changing indices. Invalid inputs,
insufficient output space and arithmetic overflow leave all outputs unchanged.

An individual size must fit the available width. Measure overlong text wrapped first; standard
`Button::SetMultiline(true)` enables matching wrapped paint with 12 DIP horizontal and 8 DIP vertical
padding on each side. Checkbox also honors this inherited option, using its own indicator/text geometry described above. The default is false, preserving existing single-line behavior. Other button
variants retain their existing text/chrome policy. The helper does not choose actions, mutate focus,
activate a host or cache application state. Cache measurements in your layout owner and recompute on
text/font/DPI/width/visibility changes; apply the returned rectangles consistently to paint/input/UIA.
At short height, reserve the action group's measured height and scroll the remaining body separately.

`Button::SetContentFontSizeDip(14.f)` opts into a 14-DIP caption; IconOnly buttons can use `18.f` for line
icons. The optional getter returns the normalized size, and `std::nullopt` restores the unchanged role default.
Finite sizes from 6 through 96 DIP normalize to 1/64 DIP; the HRESULT setter returns `S_FALSE` for an unchanged
normalized value and `E_INVALIDARG` without mutation for invalid input. Measurement and painting retain the
host's family/weight and share cached formats; internal dropdown/disclosure chevrons keep their normal metrics.
An IconOnly base Button may reuse one prepared DirectWrite layout for a single valid Unicode scalar. Layout creation
runs in the visual-only owner preparation pass, while paint keeps the current origin, brush and draw options. The
bounded layout is retired on relevant text/format/extent/flow or host-resource changes; failure and unsupported text
use the unchanged DrawTextW path. Toggle and RadioButton descendants keep their own paint paths.

A Button disclosure leaves the content to the application; the `Expander` control is the section header that owns one
content child and does the reveal, the focus recovery and the content's visibility itself (see its row above).
A Button with `SetDisclosureExpanded(bool)` exposes UIA ExpandCollapse as well as Invoke. Repeated
requests for the already acknowledged state do nothing. A changed request invokes the normal click
callback; the application updates the state, content visibility and focus. `GetDisclosureExpanded()`
returns that acknowledged optional state; `ClearDisclosureState()` removes the pattern. Disabled
buttons reject UIA state changes. The chevron rotates on the host's animation clock from the state change, so a button
hidden or scrolled out of view while it turns shows, when seen again, where the clock puts it (finished, or part way); a
native stall moves it by at most the host's hitch clamp, and an embedded application's clock moves it by whatever delta
the application passes.
Embedded hosts publish the new snapshot after preparation, using
their existing accessibility update path. Retained providers disconnect when their control is removed.

```cpp
auto* stack = root->AddChild<DxUi::StackPanel>();
stack->SetBounds(D2D1::RectF(16, 16, 320, 160));
stack->SetOrientation(DxUi::StackOrientation::Vertical);
stack->SetGap(8);
auto* caption = stack->AddChild<DxUi::Label>(L"Name");
auto* field = stack->AddChild<DxUi::TextField>();
stack->SetChildExtent(caption, 24);
stack->SetChildExtent(field, 36);
stack->ApplyLayout();
```

Grid and Tree borrow model/delegate pointers; retain these until the controls are destroyed or pointers are cleared.
Native accessibility publishing can dispatch messages during UI Automation event delivery and replace the controls.
Tree and Grid stop their selection handlers when that destroys them; Tree also skips the pending selection-set
delegate after a model-change publish destroys it. Tree's `RequestSelectVisibleItem`, `RequestAddVisibleItemToSelection`
and `RequestRemoveVisibleItemFromSelection` return false when the tree did not survive them. Do not reuse a borrowed
control pointer after such a publish.
You may rebuild or replace the controls from the host's focus-changed callback, or from a grid's or a tree's selection
delegate: a control that focused itself, and a selection made by a click, a key (collapsing the group of a selected
grid row included), UI Automation or a model change (`NotifyDataChanged`, `SetModel`, a grid's `SetSelectionMode`, or a
checkbox toggle whose model change moves the selection), touches nothing of a control the callback destroyed.
Grid also stops after checkbox, group and sort delegates replace its model or destroy it. Group-layout requests resolve
each remaining group by stable ID after callbacks. Never reuse the old sender pointer after replacing its tree.
Grid borrows the current model: after `SetModel` returns normally, the previous model may be destroyed.
Subsequent geometry and input use the replacement. Unexpected C++ failures follow the
[host fatal policy](../Specs/Core/Core_FailureHandling.md). Growing a Grid or Tree clamps its scroll to the new
viewport; changing header busy/sort state or Tree selection requests repaint.
Short of that, a callback may publish its own edit with `NotifyDataChanged` (the usual way to answer
`OnTreeToggleExpanded`, `OnGridGroupToggled` or `OnGridCheckboxToggled`) or change other controls, such as enabling a
toolbar command: the gesture still completes its reports, reveal, context menu, drag, toggle and animation. Only a focus
handler that moves, scrolls or refreshes the clicked tree or grid itself, leaving another row under the pointer, makes
that click do nothing. A right-click menu is for the pressed row wherever the selection callbacks moved it (none when they
removed it), and a published refusal of `OnTreeToggleExpanded` makes a UI Automation Expand or Collapse fail.
Grid keyboard ranges remember their moving endpoint independently of the ordered selection, so repeated Shift+Up
shrinks or extends the range correctly. Switching to single selection keeps that endpoint when it is selected.
Grid models provide row/column counts, column descriptors, cell data and stable-row lookup. Tree models provide
the visible item sequence with IDs, depth and expansion state. Supply actual populated data, stable identity and
notifications; a factory-created empty control does not demonstrate interaction.
For multiline grid summaries, set `GridCellData::multiline`, a suitable row height, and
`Grid::SetLineClamp`. The grid displays complete measured lines and marks omitted content with
an ellipsis, including explicit paragraphs; trailing line breaks are not content. A row too short
for one line still shows its first line, clipped like a single-line cell. Viewport clipping keeps
text placement stable. Copy and accessibility still expose the full model value, and hovering
shows it as a tooltip whenever lines are omitted or clipped; provide a complete detail view when
the summary alone is insufficient. The gallery includes a long French summary. Each visible value keeps its shaped
layout between paints (a repaint of unchanged cells shapes nothing, scrolling either way shapes only the rows that
enter), a very long value shapes only what it can show, wrapped or on one line (a whole right-to-left line is the
exception: its order depends on all of it), and is retained by that part, so repainting or hovering it shapes nothing.
The omission marker ends right-to-left text at its left end, an emoji at the end included, and trailing lines of other
spaces or invisible characters add nothing. Single-line cells keep their layouts the same way (a repaint shapes
nothing, a scroll shapes the entering row), and a long leading-aligned caption shapes only what its cell can show.
A grid keeps its layouts only while it paints: hidden (itself, under a hidden panel or tab page, or in a hidden
embedded view), removed from its host or given another model, it returns them all, and showing it shapes only the cells
it then shows.
See [the benchmark model](../Samples/ComplexUi/ComplexUiScene.h),
[grid tests](../Tests/Controls/DxUi.Tests.Grid.cpp), [tree tests](../Tests/Controls/DxUi.Tests.Tree.cpp), and
[gallery construction](../Tests/Controls/DxUi.Tests.Gallery.cpp) for concrete configurations and variants.

When overriding `OnFocusChanged` in a derived control, call the base implementation before
handling application-specific detail. It acknowledges `HasFocus`, which drives visible focus and
UIA keyboard-focus properties. Test both the provider state and the painted focus outline.

A host hit-tests each pointer event once and reuses that result for the cursor, hover and the event's dispatch
([pointer hit result](../Specs/UI/UI_InputAndAccessibility.md#pointer-hit-result)). A derived control, including a
subclass of a library control, turns that reuse off while it is attached unless its constructor calls
`DeclareHitTestReported()`. Declare it when your `HitTest`, `HitTestOverlay` and `GetHitBounds` depend only on bounds,
visibility, enabled state and children, or when you call `InvalidateHitTest()` whenever any other state they read
changes (a hidden hit region, an expanded part):

The declaration covers exactly the class whose constructor makes it: a subclass of `Gauge` declares again in its own
constructor. `ControlHost::DebugGetUnreportedHitControlCount()` and `DebugGetFirstUnreportedHitControlType()` say why a
host reuses nothing. DxUi requires RTTI (it uses `dynamic_cast` on controls and `typeid` for this check). A plain `Label`
(no mnemonic, no typography override) is not visually prepared; a class derived from `Label` always is, so an overridden
`PrepareVisualContent` keeps being called.

```cpp
class Gauge final : public DxUi::Control
{
public:
    Gauge() { DeclareHitTestReported(); }
    void SetHandleVisible(bool visible) noexcept { Assign(_handle, visible, Affects::Hit | Affects::Paint); }
    // HitTest reads _handle ...
};
```

Store a property in its setter with `Assign(field, value, affects)`, as the library's own controls do ([assigning a property](../Specs/UI/UI_ControlsAndLayout.md#assigning-a-property)). An unchanged value does nothing and returns `false`; a changed one is stored and routed once: `Affects::Hit` calls `InvalidateHitTest()`, `Affects::Layout` calls `InvalidateMeasure()`, `Affects::Paint` repaints and `Affects::SemanticName`, `SemanticValue` or `SemanticState` publish the change to UI Automation. Declare what reads the property: what paint, measure, hit testing or UI Automation would show stale otherwise. An optional fourth argument runs the setter's own bookkeeping (retiring a cache) after the store and before the routing; after a `true` result, return or hold `GetLifetimeToken()`, because routing can run application code that destroys the control. Several fields are assigned together as `std::tie(...)` with a `std::tuple` of values.

A host repaints only what changed: an invalidation of a control adds its painted extent, its bounds plus
`GetPaintOverhang()`, to the host's paint region, and a panel skips children whose extent misses the area being painted
([painted extent](../Specs/UI/UI_ControlsAndLayout.md#painted-extent)). A derived control, including a subclass of a library
control, is repainted with the whole view and never skipped until its constructor calls `DeclarePaintOverhang()`. Declare
it when your `Paint` draws only within your bounds plus `GetPaintOverhang()`, draws the children it paints through
`Panel::Paint` into the frame's own target with no transform of its own, changes its pixels only through your own
`Assign`, `Invalidate` or `RequestInvalidate`, and reads no state of another control (a child's hover, focus or value) that can change without invalidating you. Nothing below an undeclared control is culled, in `Paint` or in `PaintOverlay`, so a panel that paints its
children or their overlay content into a command list, an effect or another target, or draws them somewhere else, stays correct as long as it does
not declare. The default overhang is the reach of the library class you derive from (at least 3 DIP, the focus ring; 4.5 for a `Selector` button, whose ring follows its larger corner; more
for `PageIndicator`, `Slider` and `ColorPicker`, which can draw past a box too small for them; 0 for a direct `Control`
subclass). Override it when you paint farther: a halo, an elevation, a glow, and for a shadow or
blur, `PaintTransientSurface`'s included, the effect's offset plus three standard deviations. Return the reach of every state
your content and configuration allow, and invalidate while the larger value is still returned when it shrinks. An infinite
side repaints the whole view on every invalidation. The declaration, like `DeclareHitTestReported()`, covers exactly the
class whose constructor makes it.

A reach that is too small leaves stale pixels that only some invalidations reveal, so check it: put your control alone
in a root `Panel` of an `EmbeddedHost` on a transparent surface, bring it into every state it can reach (hover, press,
focus with keyboard focus visible, disabled, every option that changes what it draws, the smallest size you allow, right-to-left flow, high contrast, and with motion on, sampled while each transition runs), at 96,
120, 144, 168 and 192 DPI, prepare, read the surface (`DebugReadSurfaceForTest`) and require every pixel with any coverage
to lie inside the bounds plus `GetPaintOverhang()`, snapped outward to the device pixels they touch. The repository's own
check is [`Support.Tests.PaintReach.h`](../Tests/Support/Support.Tests.PaintReach.h) (`InkOutsideExtent`), which
[the library's verifier](../Tests/Embedded/Embedded.Tests.PaintRegions.h) runs on every library control.

```cpp
class Gauge final : public DxUi::Control
{
public:
    Gauge() { DeclareHitTestReported(); DeclarePaintOverhang(); }
protected:
    DxUi::PaintOverhang GetPaintOverhang(const DxUi::ControlHost&) const noexcept override { return {4, 4, 4, 4}; } // the needle's glow
};
```

Your `Paint` draws in DIPs into the world transform it finds and takes the pixel scale from the host
(`host.GetPaintScale()`, device pixels per DIP of the surface, exact also at an embedded view's fractional DPI, which
`GetDpi()` rounds down to a whole number), never from the device context's DPI or the world's scale: inside a translated
control at 125, 150 or 175% the context is at 96 DPI with the scale in its world
([render effects](../Specs/UI/UI_ControlsAndLayout.md#render-effects)).
Size a bitmap or snap a line from `host.GetPaintScale()` and draw it at its DIP rectangle; under a translation of whole DIPs
such a control draws the same pixels as it did before this way of painting (colour emoji can differ by a few levels),
and under a translation by whole device pixels it draws, with a few exceptions, its untranslated pixels moved by them.
The exceptions: a hairline stroke whose position is whole pixels only up to float rounding can differ in a few pixels by
a few levels, and on a window at 175% with ClearType the colour fringes of text whose start lands on a quarter pixel
change at one position in seven of a horizontal move. A `Grid`'s icon delegate is handed the context at the surface's
DPI. Below a scaled control inside such a translation the pixels are not the same as before: a scale of 1.5 changes
the antialiasing, of its text above all (up to 1,490 pixels by up to 169 levels a channel), though no shape moves by a
pixel; below a rotated control they are the same.

Touch and pen reach a control as pointer input in both hosts: a press, moves and a release through the same mouse
handlers, with `host.GetPointerDetails()` telling which pointer it is while the event is handled (its `device`, the
contact's `id`, 0 for the mouse, and for a pen its `pressure`, tilt, `barrel` and eraser `inverted`);
`GetPointerDevice()` still returns its `device`. Two fingers down at once are two contacts, each with its own capture,
and a control serves one pointer at a time. A contact Windows cancels (a palm, a lost contact) ends with
`OnCaptureLost`, never a release or a click. On a native window host a touch held still for 800 ms first cancels its
press (`OnCaptureLost`), then clicks the secondary button when it lifts; your own control cannot opt out of that long
press. While a pen is in range, a touch is a resting hand and reaches no control.

Use keyboard/focus, cancellation, disabled and hidden states alongside pointer input. Verify high contrast,
Unicode, DPI and minimum layout bounds. Consult [hosting](hosting.md) for the embedded text/UIA limitations.

`ComboBox::SetMinimumPopupItemHeight` takes a per-instance DIP minimum for popup row painting, hit testing,
scrolling and keyboard visibility. Zero restores the theme default. Finite values from 0 through 4096 are accepted;
invalid values leave the setting unchanged. `GetMinimumPopupItemHeight` returns the configured minimum, not the
effective theme height. The field bounds are independent and should also meet the consumer's touch minimum.
The popup shows fewer complete rows when space is limited and can open above the field; it does not shrink rows.
Hosts must provide space on at least one side for a full row and the popup padding, or open the selector in a larger view.
An editable ComboBox filters its popup and matches its selection against committed text: while an IME composition
previews, the open popup keeps the items of the text before the composition, and the commit filters by the result.
`GetText` reports the preview; the selected index and popup change only at the commit, or when focus leaves mid-composition.
The popup measures each item's text once, when it first opens after `SetItems`, so a long list costs one text layout per
item at that open and none while the pointer hovers, the list scrolls or the user types. Replace the items with `SetItems`
only when they change: each call measures the whole list again at the next open.

Text input shares a `TextField`'s or `ComboBox`'s document instead of copying it only while the control keeps the default
`ExportTextInputState` and `ImportTextInputState`. A derived class that overrides either one (to filter or cap input, say)
is called through it on every input path, IME included; a derived class that overrides neither can override
`KeepsDefaultTextInputState` to return `true` and keep the shared, copy-free path. `RichTextEditor` follows the same rule:
with its default state virtuals, text input reads the document's immutable source revision instead of a flattened copy,
and a derived editor that overrides either virtual is called through it on the TSF, IMM and embedded paths.

In high contrast, primary Buttons use the exact opaque selection color pair for idle, hover, pressed and focused
states. Disabled Buttons retain a border with the disabled text color; focus is visible for pointer and keyboard.
Embedded surfaces are transparent by default: consumers needing an opaque application background must paint it
from their theme in their root panel before painting the child controls.

[Primary-button contrast validation](https://github.com/RedSalamanders/DxUi/blob/1947a5b91beb029e9b99d71e0893c6075bbb29ca/docs/measurements/primary-high-contrast-2026-09-05/README.md) records the native suites, gallery and matched performance evidence.

For localized empty states, call `combo.SetNoMatchesText(L"Aucun résultat")`,
`tree.SetEmptyStateText(L"Aucune donnée")`, or `grid.SetEmptyStateText(...)` with your product's
resource strings. The controls own the supplied text. Reapply it when the language changes;
an empty string restores the English default. An open ComboBox popup updates its width.

## Tree multi-select

```cpp
class LayersPanel final : public DxUi::ITreeDelegate
{
public:
    // The selection changed to a nonempty one; `itemId` is its primary member (GetSelectedItemId). A move of the focus
    // alone (Ctrl with a movement key) reports OnTreeFocusedItemChanged instead.
    void OnTreeSelectionChanged(uint64_t itemId) override { _activeLayer = itemId; }
    // The selection changed, once per change: `ids` are the selected rows in visible order, valid during the call.
    void OnTreeSelectionSetChanged(std::span<const uint64_t> ids) override { _selected.assign(ids.begin(), ids.end()); }
    // One row was dragged; the tree moves nothing. When it belongs to the selection the drop may move them all.
    void OnTreeReorder(const DxUi::TreeDrop& drop) override
    {
        const std::vector<uint64_t> selection = _tree->GetSelectedItemIds();
        const bool wholeSelection             = std::ranges::contains(selection, drop.sourceId);
        MoveLayers(wholeSelection ? selection : std::vector<uint64_t>{drop.sourceId}, drop.targetId, drop.place);
        // The selection follows the ids, in their new order. Published here (or before the next frame), the move glides the
        // rows in view to their new places; published later, it is drawn at once.
        _tree->NotifyDataChanged();
    }
    // ...
};

tree->SetModel(&layers);
tree->SetDelegate(&panel);
tree->SetReorderEnabled(true);
tree->SetMultiSelectEnabled(true);
```

Enabling multi-select changes nothing else about a tree: until then every modifier is ignored and no set callback is made.
The focused row and the selection are separate, so a command reads `GetSelectedItemIds`, not `GetSelectedItemId`. A press
with Ctrl or Shift never starts a drag; a press on a row of a multi-selection keeps the selection until the release, so the
drag can carry it. After a model change call `NotifyDataChanged`: selected rows that are no longer visible leave the
selection (a collapsed group deselects the rows it hides, and expanding it does not reselect them). `SetSelectedItemIds`
restores a selection without a callback. The selection is a `GridSelectionModel`, so Ctrl+click, Shift+click and Ctrl+A
follow Grid; Ctrl with a movement key moves the focus and Ctrl+Space toggles it, as in a list view. The
[gallery](gallery/README.md) shows a tree with several rows selected, and the [tree tests](../Tests/Controls/DxUi.Tests.Tree.cpp)
cover each gesture.
Host navigation keys leave an empty tree selection alone. A multi-row drag rejects selected targets and descendants
of every selected row. Public Tree/Grid selection and expansion/toggle requests reject disabled controls.

For a grouped Grid with every group collapsed, Home/Down reach the first header without selecting a hidden row.
Use the logical expand arrow (Right in LTR, Left in RTL), Enter or Space to open that group through the delegate.

PageHost pages inherit density and flow direction through their PageHost, including later changes to its ancestors.
Panel, PageHost and tab layout revalidate children after mutation callbacks. `AddChild`/`AddTab` return null if a
callback retires their owner or the new child. `ClearChildren` clears the children owned at entry; reentrant additions
remain in the live panel.
`TakeChild`/`TakeTab` stop when focus/capture cleanup moves their live owner to another host or restores interaction
inside the requested branch. An empty return preserves that callback's ownership, focus, capture and tab metadata.
Before it detaches anything, `TakeChild` (and a TabControl's tab removal) calls the protected `Panel::OnDescendantDetaching` on the panel and every
enclosing panel, across non-panel containers such as PageHost. A custom container that tracks hover or capture inside its descendants overrides it to end them, as
`ScrollPanel` does for the control under the pointer or the one being pressed (a derived panel chains to its override). A gesture a ScrollPanel forwards also ends when the host capture goes away without a capture-loss callback, and a press whose handler already consumed its release (a blocking context menu) or gave the pointer to a popup takes no capture.
Legacy mutable owning spans remain available for compatibility; use the extraction APIs for ownership transfers.
Composite controls keep their own parts: `TakeChild` and `ClearChildren` on a NumericStepper or ColorPicker take nothing,
and on a TagPicker they keep its input box. A FormField keeps its label, description and validation the same way: `TakeChild`
refuses them and `ClearChildren` removes its editor, so the field takes a new editor with its text and state as they were.
Explicit page overrides still take precedence. A child promoted to the host root snapshots its previous inherited
values before reset callbacks can retire its old parent. Overlay dismissal stops traversing a retired container.

Callbacks may replace their own registration or rebuild the controls. DxUi retains the registered callable without
copying its mutable state. It releases the dispatch snapshot before checking whether an input continuation can
proceed: final captured-resource cleanup may also retire the sender. Failed allocation of replacement callback storage
keeps the prior registration installed. Rebuild consumers with matching headers and DxUi.lib. TagPicker selection callbacks receive a
snapshot valid throughout that call, including after replacement of the picker. Copy values you need afterward;
the notification does not extend the sender's lifetime.
If solid-brush creation and its fallback fail, painting omits the affected primitive and can recover on a later frame.

## Rich-text core (supporting API)

[Unicode document/projection/layout preparation](rich-text.md) is available in
DxUi.lib, together with the retained RichTextEditor v0 preview in the 35-control
catalog/gallery. Both use caller/host services without a private HWND/device/worker.
The preview supplies shared native/embedded source TSF/IME and UIA range
adapters, with Unicode 17 logical character boundaries. Rich structural/style
semantics include source-exact structural commands and the opt-in RichMarkdown
footnote preview: numbered references, reordered styled bodies and repeated
backlinks share guarded internal/UIA navigation. The RichMarkdown native C++
flowchart subset adds source-backed graphics, node/connection alternatives and
typed literal-source diagnostics. Intrinsic-width/font rejection shows exact
editable source and retries when the view changes. F2/UIA Invoke opens exact
code/HTML/metadata source in place; Esc/F2/Ctrl+Enter finishes without undoing
committed edits. Invalid fences stay literal and repairable. Real IME/AT, final extension,
platform and performance acceptance remain under the active plan.

RichMarkdown also supplies native inline/display mathematics and bounded state/class Mermaid diagrams. See [the exact syntax and limits](rich-text.md#native-in-document-mathematics-and-broader-diagrams). These objects preserve raw source ACPs and the existing document history.

When `SetOnTextChanged` and `SetOnSelectionChanged` are both registered, a committed edit runs the text callback before the corresponding selection callback. This lets consumers update document-derived facts from the committed snapshot before processing its final selection. Selection-only changes keep their immediate selection notification. A non-notifying text-service preview or cancellation notifies when the source revision changes, even at the same ACP; repeating an unchanged source revision and selection remains silent. Transient imports do not invoke the text callback or create history; `SetText` does not invoke the text callback.

Grid selection callbacks may update sibling detail controls and layout. UI Automation selection changes preserve their successful result while the same owner and model binding survive; retained providers disconnect when that binding is replaced.
