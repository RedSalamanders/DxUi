- A change of the `Tree`'s hovered row repaints only the row that lost the hover and the row that gained it.
  - Each row is repainted as paint clips it to the viewport, with no row read, and the repaint is declared for UI
    Automation. On a `Tree` of 36 rows in view at 1280x720 a move from one row to another repaints 50,400 pixels where
    it repainted the whole 921,600. A scrollbar hot change, a tooltip change, an expansion's glide and the host's own
    hover change when the pointer enters or leaves the `Tree` still repaint the whole `Tree`.
