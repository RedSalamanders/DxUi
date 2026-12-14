# W5.6 gallery tiles: connected page transition

Harness gallery capture for W5.6: the tile `pagehost-transition` in the five themes at 100, 150 and 200%
(`<percent>/<theme>/<tile>.png`). It is a `PageHost` frozen at progress 0.5 of a connected transition from a first page
to "Second page", with the "Open" button as the connected element in flight towards its target. `receipt.json` holds the
provenance (commit `3949664a8`, x64 Release, forced WARP, DPIs 96, 144 and 192, input hashes) and `tiles.tsv` the
decoded-pixel SHA-256 of each tile. The gallery draws through the native `HwndSwapChain` host, so the transition text is
grayscale (the snapshot text mode in a ClearType window).

```powershell
./gallery.ps1 -Configuration Release -Scale 100,150,200 -Tiles 'pagehost-transition' -Warp
```

These pictures need a person's eyes: no earlier capture of this tile exists to compare against.
