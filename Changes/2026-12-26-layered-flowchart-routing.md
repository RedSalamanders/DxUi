- Native Mermaid flowcharts with crossings, crowded labels or a width over one page get a second, layered layout, and the clearer one is shown.
  - Covers subgraphs, self-loops and up to 128 boxes plus links; state and class diagrams rise from 64 to 128.
  - Wide top-down diagrams stagger their captions: the reported state diagram is half as wide, Copy drops from 6 crossings
    to 1 and Move from 53 to 2.
  - A link between aligned boxes no longer steps sideways when both boxes have other links on the same side.
  - Wrapped labels are centered and arrowheads are slightly larger.
  - `EncodeDiagramSvg` and `EncodeDiagramPng` accept an optional `background` (`DXUI_HAS_DIAGRAM_EXPORT_BACKGROUND`).
  - Applications that compare pictures of diagrams must record them again.
