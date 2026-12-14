# W5.3 Per-control transform, opacity and clip

Plan item `W5.3` of the [performance and motion plan](../../../Specs/Plans/Done/PerformanceAndMotion_2026-11-13.md);
contract: [controls and layout, "Render effects"](../../../Specs/UI/UI_ControlsAndLayout.md#render-effects).

Source: the `W5.3` commit on the integration branch (base `abac856a0`), adapter WARP. The figures below are what the tests
print; each is asserted by the test named beside it, so a run that prints other figures fails.

## Gate

| Gate | Test | Result (x64 Debug, Release and ASan Debug alike) |
| --- | --- | --- |
| Opacity 0.5 on a fill, border and text control equals an offscreen group | `DxUi.EmbeddedTests.exe --test-render-effects`, "opacity 0.5 equals the offscreen-group reference on WARP" | 0 pixels differ (largest channel difference 0) over a transparent view and over a card; 11,996 and 382 pixels differ from opacity 1, so the comparison sees the fade |
| FX5 with ten animated opacities | "FX5 ten animated opacities" (same executable) | 120 measured frames, a retarget every 6 frames: 1,200 layers pushed, 0 layers created, 0 allocations in the frames, 0 in the 200 assignments |
| Hit testing and UI Automation bounds under rotation and scale | "hit testing and UIA bounds under rotation, scale and clip" | a 100 x 40 control at (100, 100): unrotated 100,100 100x40; rotated 90 degrees 130,70 40x100; rotated 45 degrees 100.50,70.50 98.99x98.99 (the box of the turned corners); scaled 2 50,80 200x80; clipped 50,80 100x80 |
| Incremental against fresh, both hosts | embedded "render-effects oracle"; native `TestNativeIncrementalParityRenderEffects` (Rendering suite) | two seeds of 40 steps each, 0 differences on both hosts; embedded 102 region rectangles, 185 layers, 34 skipped subtrees; native 1,792 layers, 224 skipped subtrees, 0 W4.9 verifier mismatches |
| An unseen control lands | "unseen effects are held and land" | scrolled out: 1 tick, 1 held request, the opacity lands on 0.25 |
| Reduced motion lands at once | "effects land at once under reduced motion" | with motion reduced, an animated opacity, transform and clip each read their target at once and no frame is requested |
| A no-op assignment invalidates nothing | "a no-op assignment makes 0 invalidations"; the assignment gate rows `Control::SetRenderTransform` and `Control::SetOpacity` on both hosts | 0 invalidations, 0 hit-revision moves |
| A rounded clip keeps its geometry | "a rounded clip makes its geometry once" | 30 animated frames: 0 geometries created after the first, 21 layers pushed |
| No cost without effects | "effects cost nothing without them" | `sizeof(Control)` 304 bytes in Release (344 in Debug), unchanged: the side-state pointer replaces the form-properties pointer |

## Gallery

`Panel / Transformed and faded` is a new tile, last on the sheet so that no other tile moves: a `CardPanel` (a `Label` and
a `Button`) with a rounded clip of radius 10, a `Rotation(-6)` render transform and opacity 0.6. Captured with:

```powershell
./gallery.ps1 -Configuration Release -Scale 100,150,200 -Warp
./gallery.ps1 -CompareBefore <base capture>/receipt.json -CompareAfter .build/gallery/x64/Release/tiles -Scale 100,150,200
```

Parity against a capture of the base `abac856a0` (the same command, same machine, forced WARP): 1,350 tiles, all 1,335 that
existed before identical (445 at each scale); the 15 new tiles have no "before". The [G1 receipt](../G1/README.md) predates
items that changed other tiles, so it is not the reference here. The retained tiles are the new one in the five themes at
the three scales, under [gallery-tiles](gallery-tiles) (`<percent>/<theme>/<tile>.png`), with the capture's
`receipt.json` and `tiles.tsv`. The docs gallery is not republished by this item.
