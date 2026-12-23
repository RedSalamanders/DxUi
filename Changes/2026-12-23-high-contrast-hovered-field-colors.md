- In High Contrast the hover of a `TextField` or `ComboBox` mixes no color: the fill stays the field's own, and an
  unfocused field's border takes the theme's text color whole, so that it differs from a focused field's focus stroke.
  The drop button of a Window or Modern `ComboBox` keeps its own fill and takes the same border (a Modern box has no
  outer border, so that alone shows its hover); the split line of a Window or Edit box takes the color of the button's
  border. The fields of `NumericStepper`, `ColorPicker`, `TagPicker` and `RichTextEditor` follow. Light, Dark and
  rainbow do not change.
  - Not covered: a focused `TextField` and a `RichTextEditor` drawn without a border show no hover; the clear and
    reveal buttons of a field keep their translucent fill; the palette's own entries, partly derived by mixing, are
    unchanged; a theme whose focus stroke is its text color draws hovered and focused borders alike.
  - Validation: the `Theme` suite checks every colour of both hovered styles, in each `ComboBox` variant, focused or
    not and open or not, against four high-contrast palettes, and the hover mixes of Light and Dark for equality.
