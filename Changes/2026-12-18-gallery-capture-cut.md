- The gallery tile capture now cuts every tile exactly to its card at every scale: at 175% it rounded each tile edge
  in double precision while the library snaps the card's frame in float, so 31 of 93 tiles lost the second pixel of
  their frame on the right and 11 began one background column early. The cut uses the library's float rounding;
  `Measure-GalleryTileFrame` in `Tools/GalleryCapture.psm1` measures the four frame edges of a picture (tooling test).
