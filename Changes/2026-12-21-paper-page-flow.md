- In a two-column paper, a quote or an ordinary callout of the full-width part (before `PaperLayout::wideUntil`) kept
  no space at its right: its shading ended at the text and its UI Automation rectangle was 6 DIP narrow. Its frame now
  passes its content by 6 DIP on both sides, as in a column.
  - Where `wideUntil` falls inside a themed panel (`[!NOTE]` and its like) that ends with a code block, the panel's
    bottom edge was placed beyond the right edge of the page. The end of a panel now has the width of the content
    above it, and a full-width region that follows two columns starts at the left margin, below the lower of them.
  - `PreparedSemanticGeometry::DrawPageOutlines` draws nothing for a viewport that is not finite or is reversed, as
    the drawing of the pages already does; a bottom that was not a number made it loop without end.
  - Validation: `EditorControls` tests of the quote frames, the page flow, the panel's bottom edge in a software
    picture and the page outlines.
