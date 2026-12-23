- In High Contrast a hovered `TextField` or `ComboBox` no longer shows mixed colours. Its fill stays the field's own,
  and its border takes the theme's selection colour whole, or the accent or the text colour where the selection
  colour does not stand out on the window. The drop button's border of a Window or Modern `ComboBox` does the same.
  The fields of `NumericStepper`, `ColorPicker`, `TagPicker` and `RichTextEditor` follow. Light, Dark and rainbow do
  not change.
  - Validation: the `Theme` suite checks every colour of both hovered styles, in each `ComboBox` variant, focused or
    not and open or not, against four high-contrast palettes, and the hover mixes of Light and Dark for equality.
