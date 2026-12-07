# W5.12 Materials: receipts

Taken on 7 December 2026, x64 Debug, by the item's worker on a busy shared machine (other builds running): the timings
below are indicative only; the judged run is the conductor's.

| File | What |
| --- | --- |
| `popup-surfaces-x64-debug.log` | `DxUi.EmbeddedTests.exe --test-popup-surfaces` (WARP), exit 0: the W2.4 tests and the W5.12 tests (content follows, region frames equal whole frames with the verifier on, one pyramid for disjoint panes, High Contrast, W5.3 transform, scratch bound, transient surface, hidden-window DWM read-back), FX2's 0 GDI captures and at most 1 pyramid per frame. |
| `measure-surface-backdrop-hardware-debug.log` | `DxUi.EmbeddedTests.exe --measure-surface-backdrop Hardware` (NVIDIA GeForce RTX 5080): GPU time by D3D11 timestamps around `Prepare` of a 400 by 360 DIP view with an open ComboBox list, Acrylic against Solid. |
| `measure-surface-backdrop-warp-debug.log` | The same on WARP (Microsoft Basic Render Driver). |
| `combo-popup-acrylic-parity-failure-x64-debug.log` | The finding the review corrected: the `combo-popup-acrylic` incremental-versus-fresh script, seed `0x5EED0251`, step 14, 14,776 pixels differed by one level of alpha (Direct2D's Gaussian read the level at an offset and from a bitmap size that depended on the copied region). Since the blur reads the extent copied to the origin of a scratch of its own, the script passes and runs always in both hosts. |
| `gallery-warp/` | `gallery.ps1 -SkipBuild -Warp -Theme light,dark,high-contrast -Tiles ...`: the new tile "ComboBox / Acrylic open over text" (Solid under High Contrast), "ComboBox / Window open" and "Menu / Submenu state + icon" (the menu popup without its own shadow margin) in Light, Dark and High Contrast, with `tiles.tsv` (pixel size and SHA-256 per tile) and the harness log. |

GPU time of one frame (median of 200 after 20 warm-up frames):

| Adapter | DPI | Solid | Acrylic | Acrylic minus Solid | Copied pixels per frame |
| --- | --- | --- | --- | --- | --- |
| RTX 5080 | 96 | 20.8 us | 31.2 us | 10.4 us | 144,000 |
| RTX 5080 | 144 | 35.6 us | 43.8 us | 8.3 us | 324,000 |
| RTX 5080 | 192 | 35.4 us | 45.9 us | 10.6 us | 576,000 |
| WARP | 96 | 1,931.7 us | 559.6 us | -1,372.1 us | 144,000 |
| WARP | 144 | 3,092.6 us | 1,218.0 us | -1,874.6 us | 324,000 |
| WARP | 192 | 3,455.3 us | 7,522.8 us | 4,067.5 us | 576,000 |

The difference is the pyramid, the pane's blur and its draw, less what the Solid list does that the Acrylic list does not:
a Solid list over content runs its two shadow passes every paint, a blurred list draws its shadow from a bitmap (W2.4).
That is why WARP, where the shadow passes are dear, shows a negative difference at 96 and 144 DPI. WARP's timestamps cover
work its rasterizer threads do in the frame, and its 192 DPI p90 (23 ms for Solid) shows the machine's load. The pyramid
alone is not separated from the blur.
