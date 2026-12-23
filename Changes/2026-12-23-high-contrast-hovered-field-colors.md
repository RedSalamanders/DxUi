- In High Contrast a hovered `TextField` or `ComboBox` no longer shows mixed colours. Its fill stays the field's own,
  and its border takes the theme's text colour whole, so that it differs from a focused field's focus stroke. The drop
  button of a Window or Modern `ComboBox` keeps its own fill and takes the same border; the split line of a Window or
  Edit box takes the colour of the button's border. The fields of `NumericStepper`, `ColorPicker`, `TagPicker` and
  `RichTextEditor` follow. Light, Dark and rainbow do not change.
  - Validation: the `Theme` suite checks every colour of both hovered styles, in each `ComboBox` variant, focused or
    not and open or not, against four high-contrast palettes, and the hover mixes of Light and Dark for equality.
