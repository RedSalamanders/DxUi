# W5.7 gallery tiles at 100, 150 and 200%

The harness gallery captures that the `W5.7` gate of the
[performance and motion plan](../../../Specs/Plans/Done/PerformanceAndMotion_2026-11-13.md) names: the `Grid / Cell variants`
tile at 100, 150 and 200% in the five gallery themes (15 tiles), after `W5.7`'s scrolling feel (pixel offsets and the
scroll edge fade).

- `<percent>/<theme>/<tile>.png`: the captured tiles.
- `receipt.json`: provenance. The `W5.7` commit rebased on integration tip `0f695c0a3` (`sourceCommit`; `sourceDirty: true`
  only because this folder was not yet committed; the hashes of the capture inputs are in `benchmarkInputs`), x64 Release,
  adapter WARP (forced), DPIs 96, 144 and 192.
- `tiles.tsv`: pixel size and SHA-256 of the decoded pixels of each tile.

| Tile | 100% | 150% | 200% |
| --- | --- | --- | --- |
| `grid-cell-variants` | 436 x 176 | 654 x 264 | 873 x 352 |

The tile's grid has more rows than it shows, so it can scroll down and draws the edge fade (`scroll-edge-fade`, 16 DIP)
over its last visible row; at the top it rests at offset 0 and draws none. Against the [G1](../G1/README.md) receipt at
100 and 150%, the High Contrast tiles are pixel-identical (the token is 0 there) and the other four themes differ
(`gallery.ps1 -CompareBefore ../G1/receipt.json -CompareAfter . -Scale 100,150 -Tiles grid-cell-variants`: 1 of 5
identical at each scale).

Scenario: the Gallery suite of `DxUi.ControlTests.exe` renders each theme's sheet offscreen, without activation, after
giving every host the requested DPI through `WM_DPICHANGED`, and crops the tile. Only library-owned synthetic content is
drawn. Command:

```powershell
./gallery.ps1 -Configuration Release -Scale 100,150,200 -Tiles 'Grid' -Warp -OutputDirectory Measurements\PerformanceAndMotion_2026-11-13\W5.7
```
