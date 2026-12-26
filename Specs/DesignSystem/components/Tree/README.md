# Tree

`SetAppearance` can expose a pane's background and remove the outer frame. An outline may hide decorative
expanders while retaining its hierarchical model, keyboard expansion and UIA semantics. File lists can reserve
the expander lane for leaves to align their icons. High contrast always retains its system surface and perimeter.

`neutralDecorations` uses subdued file/folder ink and quiet count badges. `TreeItemData::badgeIsDot` renders a
small state dot while retaining `badgeText` as the TreeItem UI Automation `ItemStatus`; `Name` remains the row text.
Paint and exposed row metrics share one calculation.

Inactive selected rows prefer `selectionText` on `selectionInactiveFill`; the
shared contrast resolver replaces an unreadable preferred token. High contrast
retains the explicit system Highlight/HighlightText pair. Icons and expanders
follow the resolved row text color.

Hierarchical list over a borrowed model with expand/collapse, badges and optional multi-select.

- **Consumer supplies**: a borrowed `ITreeModel`, optional `ITreeDelegate`, stable IDs for selection/expansion; `NotifyDataChanged` whenever the visible rows change, before the tree next receives input. A model that can find an id's row without reading rows overrides `FindVisibleItemById`; otherwise the tree keeps a 12-byte-per-row id index ([lookup contract](../../../UI/UI_ControlsAndLayout.md#tree-item-lookup-and-model-notifications)). Read selection membership from `GetSelectedItemIds` (visible order) and `OnTreeSelectionSetChanged`; `GetFocusedItemId` and `OnTreeFocusedItemChanged` report independent keyboard focus.
- **Badge-only updates**: a legacy mutable model may call `NotifyItemPresentationChanged(itemId)` after changing only badge text/tone/dot on a visible row. The row IDs, order, text, depth, child/expanded state and visible membership must remain unchanged. The call refreshes badge/tooltip measurement, paint and `ItemStatus` without reconciling selection, focus, order or scroll; it returns false without publication for missing/nonvisible rows and prepared-row sources. Use `NotifyDataChanged` for other model changes.
- **Rows that load later**: a model that also derives from `ITreeRowAvailability` may report visible rows Pending or Failed. Such a row keeps its fill, focus ring and chevron; in place of its icon, text and badge it draws one pill 8 DIP high, 60% of the text rectangle wide (at most 160 DIP) from the leading edge, in the Grid's placeholder style (a tint of the row's fill; a 1 DIP outline in high contrast). A failed row draws no pill but its failed-state text ("Unavailable", or `SetFailedStateText`) in the label's place and font, with an ellipsis, in the Grid's failed-text colours (`errorText`, the row's own text when selected), at once and never pulsing. A pending row shows nothing for its first 150 ms; pending pills then pulse on `curve.loop` in 50 ms steps (held at full opacity under reduced motion). Its UI Automation `Name` and `ItemStatus` are the pending-state text ("Loading") or failed-state text ("Unavailable"). A node whose children are pending shows the model's own pending child row ([contract](../../../UI/UI_ControlsAndLayout.md#tree-asynchronous-rows)). The preview shows a pending and a failed row (static); the harness capture is the gallery tile `Tree / Rows that load later`.
- **Metrics**: row 28, indent 16; badges min 28×16, max height 18, padding 16. Row hover fill fades in and out on `spring.micro` (about 220 ms; only the fill moves, a selected row shows its selection, and High Contrast and rainbow mode land at once; [row hover](../../../UI/UI_ControlsAndLayout.md#tree-row-hover)). The selection look fades in and out on `spring.micro` too (about 220 ms; every colour the selection changes moves with it, from the row's unselected look with its hover fill where that stands; the count of four is of the rows in view, so a row out of view takes no look and a click that replaces a selection out of view fades the clicked row in; a change that scrolls compares the rows in view after the scroll, the rows a one-row scroll brings in included; a change of more than four rows in view, select all, a view of more than about 125 rows, High Contrast, rainbow mode and a model change land at once; the change copies nothing and its work is bounded by the rows in view; [row selection](../../../UI/UI_ControlsAndLayout.md#tree-row-selection)). Expander chevron on `spring.control` (about 420 ms, with a trace of overshoot); expansion and collapse on `spring.spatial`, drawn without overshoot and landing at its first arrival (about 283 ms at any row count; [motion contract](../../../UI/UI_ControlsAndLayout.md#tree-expansion-and-collapse-motion)).
- **Scrolling**: a wheel notch glides on `spring.spatial`, a touch drag pans and flings with a rubber band at the ends (a touch drag never reorders rows), and content scrolled past the top or bottom edge fades out over `scroll-edge-fade` (16 DIP, `ThemePalette::scrollEdgeFadeDip`) in its background colour, when the tree draws its own background; no fade in high contrast ([scrolling feel](../../../UI/UI_InputAndAccessibility.md#scrolling-feel)).
- **Reorder drop**: after a reorder drop, the change the application publishes for it inside `OnTreeReorder`, before the tree's next paint (in one notification or several; a change published after that paint is drawn at once) glides the rows in view from where they were drawn to their new places on `spring.spatial` (the dragged row, drawn above the rows it crosses on the tree's background, its visible children with it, and the rows between); no setter, no picture, and the state is at rest from the change on. It lands at once under reduced motion and at any other change; any other data change is drawn at once ([Tree reorder drop](../../../UI/UI_ControlsAndLayout.md#layout-transitions)).
- **Colors**: selected rows `selectionFill`/`selectionText`, unfocused `selectionInactiveFill`, hover `hoverFill`; rainbow mode tints rows by a stable hash. Inactive text keeps `text` when it reaches 4.5:1 against the composited row fill, otherwise uses the more contrasting pure black or white. High contrast keeps the supplied `selectionText` exactly. The icon of an unselected row is `selectionFill` blended 25% toward the text, except in a high-contrast theme where that colour does not reach 4.5:1 against `windowBackground`: there the accent when it does, `text` otherwise.
- **Selection and focus**: a tree that never enables multi-select remains single-select. Focus-only movement preserves selection in either mode; removing the selected row leaves an empty single selection while retaining focus. Adding a different item to an occupied single selection is refused, and adding the same item is idempotent. Selection callbacks report membership changes; the focused-item callback reports focus changes. In multi-select, every selected row takes the selection colors, and only the focused row draws a 1 DIP ring inset 1.5 DIP, even when it is not selected. The ring keeps `focusStroke` when it contrasts with the resolved painted fill, falling back to the more contrasting pure black or white; high contrast uses `selectionText` on selected rows. Click selects one row and sets the anchor, Ctrl+click toggles and moves the anchor, Shift+click (or Shift with a movement key) selects the visible range from the anchor, Ctrl with a movement key moves focus alone, Ctrl+Space toggles the focused row and Ctrl+A selects every row. A right-click on a selected row keeps the selection. A reorder drag still names one row, and a press with Ctrl or Shift never starts it.
- **Single-click invocation**: `SetInvokeOnSingleClick(true)` opts in to invoking an item after a completed click on its row. The press/release must resolve to the same current item; release outside the row or cancellation does not invoke. The expander continues to expand/collapse only. Selection still follows the pointer-down gesture; Enter invokes the focused row, Space does not invoke in this mode, and a double-click does not invoke a leaf twice. The default `false` preserves existing behavior including Space and double-click handling.
- **Typography**: `SetTypographyOverride` optionally configures a bounded font size (6–96 DIP, normalized to 1/64 DIP) plus regular and current-row weights (100–900); current/focused rows use `currentFontWeight`. `nullopt` preserves the existing Body role format.
- **Flow direction**: RTL mirrors expander, icon, badge and text layout; pointer expander targeting and left/right group traversal follow the mirrored direction.

## Optional prepared accessibility rows

`ITreeModel::CapturePreparedAccessibilityRows()` can return a shared immutable source for the current visible-row
semantics. The source includes every visible row, including offscreen rows. Its reads are bounded and allocation-free:

```cpp
[[nodiscard]] std::shared_ptr<const DxUi::IPreparedTreeAccessibilityRows>
    CapturePreparedAccessibilityRows() const noexcept override
{
    return preparedRows_; // Retain an already prepared source; do not build or traverse it here.
}
```

Return an empty pointer to use the existing row-by-row capture through `GetVisibleItemCount()` and
`GetVisibleItem()`. The source's `GetCount()` must match the model's visible item count; a mismatched source is
discarded and the existing capture path is used. `GetItem(visibleIndex)` and `FindItem(itemId)` return an
`std::optional<TreeAccessibilityItemView>`; missing indexes or IDs return an empty optional. Each view reports its
visible index, stable item ID, text, depth, child presence, expanded state, and optional borrowed `badgeText`, which
DxUi exposes as `ItemStatus` (empty when omitted). `Name` remains the row text.

Treat shared source identity as a semantic epoch. Keep the same source while the ordered visible rows and each row's
ID, text, depth, `hasChildren`, `expanded`, and badge status values are unchanged. Publish a new source identity
when any changes, including a sequence reorder or a same-count replacement. Selection is independent and does not require a new source.
The identity lets accessibility snapshots invalidate old Tree children without traversing rows to compare them. The
focused item, read from the old and the new source with `FindItem`, also reports its own expansion change.

Text and badge status are borrowed from the source. Keep their backing storage valid for every read while any shared reference to the
source can be read; storing row strings in the immutable shared snapshot is a straightforward way to provide this
lifetime. The consumer owns bounded, allocation-free query/capture behavior, source preparation and admission, and
the lane on which final source destruction occurs. Account for retained references released by foreign readers.
DxUi does not start a row-preparation worker or choose a preparation lane. The default null source preserves the existing behavior.
The [current library evidence](../../../../Measurements/PreparedTreeAccessibility/2026-10-10/README.md) covers the source API and
notification/lifetime behavior before badge-status publication; validation of badge-status UIA events remains pending.
The consumer's admission, retirement and latency qualification remains separate.

The preview shows the default palette's resolved contrast colors. Custom fills, alpha and rainbow tints are resolved by the native control. This is a static HTML rendition styled by `bundle.css`; the gallery captures under Assets › Gallery are the authoritative rendering.
