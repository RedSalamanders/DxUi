# W5.4 slice one: the control motion catalog's pictures at frozen progress

The gate of plan item W5.4 asks for "harness gallery captures at frozen progress 0, 0.5 and 1 per row in Light, Dark and
High Contrast". This folder holds them for the first slice's 46 catalog rows.

## What the folder holds

| Path | What |
| --- | --- |
| `tiles.tsv` | One line per picture of the FULL capture (816 pictures: both directions of every row): relative path, width, height, SHA-256 of the pixels (the BGRA bytes read back from the render target, not of the PNG file), and `moves`. |
| `light/`, `dark/`, `high-contrast/` | The pictures of the `on` direction only (408 PNG files, 912 KB in all), at progress 000, 050 and 100: `<row>-on-<000\|050\|100>.png`. The `off` direction (the way back) is in `tiles.tsv` by hash only. |

Row names are file-safe (lower case, letters and digits, `-` for the rest). Each picture is the whole 480 by 240 render
target of the test fixture; the row's control sits in its top left corner (200 by 60 DIP view) on the theme's window
background. `moves` is `yes` when the three frozen pictures of one change (0, 0.5, 1) are not all equal.

## The command

```
.build\x64\Debug\DxUi.EmbeddedTests.exe --capture-control-motion=<directory>
```

It creates no window (a WARP device, no swap chain), runs every catalog row in Light, Dark and High Contrast, both directions
of the change, and writes `<directory>\<theme>\<row>-<on|off>-<000|050|100>.png` and `<directory>\tiles.tsv`. The
rendering is the one `FrozenPicturesFollow` checks in the catalog test (`RenderFrozenChanges` in
`Tests/Embedded/Embedded.Tests.ControlMotionCatalog.h`); the capture alone clears the target to the theme's window
background so that Light text can be read. The folder here was produced with `<directory>` = a scratch folder, and the `off`
pictures were then left out.

Configuration and adapter: Debug, x64, WARP (Microsoft Basic Render Driver). Source: the change of plan item W5.4 that adds
the option, captured on 9 December 2026 before it was merged.

## Counts

- 46 catalog rows; 136 row runs (Light 45, Dark 45, High Contrast 46: the row written for High Contrast runs in that theme
  only), 2 directions, 3 progress values: 816 pictures, 408 of them here.
- Reproducible: the command was run twice into two scratch folders and the two `tiles.tsv` files are byte-identical
  (SHA-256 of the file `B112D02068CB9D457A2E64D9EBE9BDBCA1639631001B7026C3AADB9B04D2CC1F` both times). No row is
  irreproducible.
- 744 pictures move (`yes`), 72 do not (`no`): 12 rows, both directions, 3 pictures each.

## Rows that do not move, and why

All twelve are in `high-contrast/`, and all are focus rows: in High Contrast the focus ring and the focus tint arrive on the
frame focus arrives and leave on the frame it goes, with no fade (the rule of W5.4 review M6), so the change makes no
motion start and the pictures at 0, 0.5 and 1 are the same, the picture after the change: `button-focus-tint-and-ring`,
`button-focus-ring-and-tint-in-high-contrast-no-fade`, `toggle-focus-ring`, `checkbox-focus-ring`, `radiobutton-focus-ring`,
`selector-focus-tint-and-ring`, `slider-focus-ring`, `pageindicator-focus-ring`, `tabcontrol-focus-ring`,
`splitter-focus-ring`, `colorswatch-focus-selection-border-and-ring`, `colorpicker-focus-ring`. Reduced motion is not a
theme of this capture (it lands every row at once by rule; the catalog test covers it).

## What these pictures do not show

The catalog's "High Contrast" theme is the default light palette with the theme's `highContrast` flag set
(`MakeCatalogTheme`, `Tests/Support/Support.Tests.ControlMotionRows.h`), not a system High Contrast palette. The flag
changes the rules (no focus fade, the accent-only slider thumb, ...) but a row whose colors do not read the flag is
bit-identical to its Light picture (the Toggle and Button hover rows are). The High Contrast folder therefore shows the
flag's rules on a light palette, not the system's black-and-yellow themes.
