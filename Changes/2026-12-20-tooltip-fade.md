- Control motion, third slice (W5.4): the host's tooltip fades in and out under `curve.fade` through the motion core.
  - The tooltip the window host and the embedded host draw fades in at its show and out at its hide (140 ms); it
    appeared and vanished at once before. The tooltip's state, its delays, its inspection, hit testing and UI Automation
    change at once as before; only the picture follows. A hide keeps the picture's text and layout until the fade lands.
  - Each frame of a fade repaints the tooltip's rectangle as a region, allocates nothing once warm and is counted by the
    new `frame.tooltipFadeTicks` work counter; a tooltip at rest costs no tick and no wake. Reduced motion, a hidden or
    detached host, the end of an inspection and a DPI change land the fade at once. A `TooltipLayer` in a control tree
    does not fade.
  - The catalog cannot drive the host's own layer, so tests of the tooltip on both hosts prove the catalog's clauses.
