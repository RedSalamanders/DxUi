- Every control can be turned, scaled, faded and clipped without changing its layout (plan W5.3, `DXUI_HAS_RENDER_EFFECTS`):
  `Control::SetRenderTransform`, `SetOpacity` and `SetClip` (a rectangle or a rounded rectangle, `ClearClip`), with
  getters that return the target, each at once or animated under a `PropertyMotion` and at once under reduced motion. The
  transform applies to the subtree about the centre of the control's bounds; an opacity between 0 and 1 draws the subtree
  as one group (a layer with no layer object, so nothing is created per frame); opacity 0 draws nothing (`PopupLayer` content inside is drawn at full opacity) but is still hit;
  the clip limits hits. Hit testing goes through the inverse transform, the paint region and culling follow the
  transformed extent, and UI Automation reports the box of the transformed bounds. A control without effects stores and
  pays nothing; `sizeof(Control)` is unchanged. Known gaps: pointer event positions, caret and IME rectangles, tooltips,
  `ComboBox` popups and context menus are not mapped through a transform.
