# W5.3 gallery tiles: transformed and faded panel

Harness gallery capture for [W5.3](../README.md): the new tile `panel-transformed-and-faded` in the five themes at 100, 150
and 200% (`<percent>/<theme>/<tile>.png`). It is a `CardPanel` holding a `Label` and a `Button`, with a rounded clip of
radius 10, a `Rotation(-6)` render transform and opacity 0.6. `receipt.json` holds the provenance (this change's working tree
on base `abac856a0`, x64 Release, forced WARP, DPIs 96, 144 and 192, input hashes) and `tiles.tsv` the decoded-pixel
SHA-256 of each tile. The gallery draws through the native `HwndSwapChain` host.

```powershell
./gallery.ps1 -Configuration Release -Scale 100,150,200 -Tiles 'panel-transformed-and-faded' -Warp
```

Parity of every other tile against a capture of the base is in the [W5.3 README](../README.md#gallery).
