# ComboBox

Drop-down selection in three variants: Window, Modern and Edit (editable text with filtering).

- **Consumer supplies**: `Item` records via `SetItems`; `SetOnSelectionChanged`, text/submission callbacks and popup requests. For touch call `SetMinimumPopupItemHeight(48.0f)`.
- **Metrics**: `radius-sm` for Window/Edit, `radius-md` for Modern; drop button 22 DIP (20 compact); popup padding 4, up to 8 visible items.
- **Colors**: field as TextField; popup `overlayBackground` with `overlayBorder` and `shadow-popup`; selected item `selectionFill`/`selectionText`, hover `hoverFill`. The field's hover, open and focus looks move under `spring.micro` for every variant (the field and drop button colors between their resting looks; the Modern drop button background and focus accent fade); the popup shows and goes at once; in High Contrast hover, focus and the open look show and leave at once, and hover mixes nothing: the fill stays `inputFill`; unfocused, the border of a Window or Edit box takes `text` whole; a Window or Modern drop button keeps `buttonFill` and its border takes `text`, focused or not; a Modern box draws no outer border, so that border alone shows its hover. The popup's item highlight fades from row to row under `spring.micro` with the Solid popup material; it moves at once in High Contrast, in rainbow mode, under the `Remove` form of reduced motion and under a blurred popup material (Mica, MicaAlt, Acrylic).

The preview is a static HTML rendition styled by `bundle.css` from the tokens; the real control is painted by DxUi.lib with Direct2D. The gallery captures under Assets › Gallery are the authoritative rendering.
