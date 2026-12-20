- The video memory contract now says on which adapter each figure of the unseen trim was measured, and adds those of
  the NVIDIA GeForce RTX 5080 that the test machine picks since 20 December 2026; the library is unchanged.
  - On the RTX 5080 the trim's former Direct2D `ClearResources` left no growth: over 6 and 20 hides or minimizes of the
    1080p FX13 window, in both modes, the first show ends 49,152 B below the level before it and the later ones leave
    nothing, with the clear and without it. Without the clear the unseen window keeps 262,144 B of Direct2D's caches
    above what its closed window leaves (9,478,144 B against 9,216,000 B); on the AMD Radeon it kept nothing.
  - The `WindowHost` tests of a minimized and a hidden window, and of a minimized one beside an `EmbeddedHost`, held the
    unseen window to its closed window's level exactly, which only that Radeon met. They now require that level exactly
    once Direct2D's caches are cleared through the test seam, and at most 1 MiB above it before, and print both.
  - Run alone by name with `DXUI_TEST_UNSEEN_SPELLS_REPORT=<spells>`, the minimized and hidden window tests report the
    spells with and without that clear instead of judging; this measured the figures above.
