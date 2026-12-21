- A focused `TextField` 8 DIP wide or less drew its accent bar inside out, up to 4 DIP outside its bounds on each side at
  width 0, and one less than 2 DIP tall drew it above its top edge; a focused `ComboBox` of the Modern variant less than
  6 DIP tall drew its left accent upside down, up to 3 DIP above and below its bounds. Each accent now shows only where the
  bounds leave it room, and the `TextField`'s bar stays below its top edge. Controls of ordinary size draw what they drew.
  - Validation: `DxUi.EmbeddedTests.exe --test-small-bounds-paint` reads the accent's own pixels of a focused `TextField`
    and `ComboBox` at widths and heights from 0 to 9 DIP and at 200 by 40 DIP.
