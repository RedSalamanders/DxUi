- Every control can be turned, scaled, faded and clipped without changing its layout (plan W5.3, `DXUI_HAS_RENDER_EFFECTS`):
  `Control::SetRenderTransform`, `SetOpacity` and `SetClip` (a rectangle or a rounded rectangle, `ClearClip`), with
  getters that return the target, each at once or animated under a `PropertyMotion` and at once under reduced motion. The
  transform applies to the subtree about the centre of the control's bounds; an opacity between 0 and 1 draws the subtree
  as one group (a layer with no layer object, so nothing is created per frame); opacity 0 draws nothing (`PopupLayer` content inside is drawn at full opacity) but is still hit;
  the clip limits hits. Hit testing goes through the inverse transform, the paint region and culling follow the
  transformed extent, and UI Automation reports the box of the transformed bounds. A control without effects stores and
  pays nothing; `sizeof(Control)` is unchanged. Pointer positions reach a control in its own coordinates, and what is
  placed in the host from it is placed where the control is shown: context menus (from a right click or the keyboard),
  tooltips, the caret and IME rectangles, the text extents of the TSF and embedded text services and the embedded text
  hit test,
  `ComboBox` popups and `MenuBar` menu anchors. UI Automation's text range rectangles and its text `RangeFromPoint` follow
  a moved text control too. The caret, IME and text-service rectangles of a control inside a scrolled
  `ScrollPanel` now follow its scroll offset as well.
  A `ScrollPanel` hands its children pointer positions in their own coordinates, and an open `ComboBox` that is
  transformed keeps its popup open for a click on the popup where it is drawn.
  When a transform or clip moves a control under a resting mouse, hover follows it at the next tick in both hosts (the
  mouse only, never with a button held or a capture, and no work in a tick without such a change). The wake for it is
  asked only after the change is written, so an embedded application whose preparation callback destroys the control
  no longer leaves the setter reading freed memory; a host that cannot tick keeps the hover for its next tick.
  The mouse cursor is resolved where a transformed control is drawn, so a moved `TextField` or `Splitter` shows its own
  cursor there.
  Under a rotation or a skew, axis-aligned clips (a `ScrollPanel` viewport, text editors, `Grid`, `Tree`) and anchor
  rectangles are the bounding box of the turned rectangle; clipping containers under rotation or skew are not supported.
  - The text service's point query (`GetACPFromPoint`) and the rich text elements UI Automation exposes (the element
    found at a point, and the bounding rectangles of a semantic element and of a code block's copy button) now follow
    a transformed control too, as the extents and range rectangles already did. This includes a control inside a
    scrolled `ScrollPanel` (the point query) and the rich text editor's annotation rectangles.
