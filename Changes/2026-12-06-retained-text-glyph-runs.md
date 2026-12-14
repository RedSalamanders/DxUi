- Keep a host-drawn string that draws only plain glyph runs on one line as the glyph runs captured from its layout, and
  release the layout (plan item W6.5, the capture and draw of the Grid's W9.4 cells generalised to any render target):
  about 434 B per retained string all-in against about 18 KB, so FX12's 1,014 strings hold 0.44 MB of heap instead of
  18.2 MB on the hardware adapter and on WARP, and FX5's 34 strings 15 KB instead of 614 KB. Colour fonts, several lines,
  trimming signs and strings first drawn rotated or mirrored keep their layouts; an entry held as runs that meets a
  rotated draw rebuilds its layout once. WARP pixels equal DrawTextLayout byte for byte in Latin, right-to-left, CJK,
  combining-mark and fallback-font text at 96, 144 and 192 DPI, and the W2.1 equivalence oracle stays exact. Glyph runs,
  the Grid's included, now round the baseline as DirectWrite does under a transform whose translation is a fraction of a
  DIP above 96 DPI (a pixel off before), and a scroll step's capture reuses released run storage instead of allocating.
  The judged FX12 frame CPU comparison on a quiet machine remains open.
