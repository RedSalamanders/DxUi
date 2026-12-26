- Crisp geometry in motion (W5.13): a `ScrollPanel` draws its scrolled content on whole device pixels.
  - The content is drawn under its offset rounded to the nearest device pixel, through the paint at device scale that
    translated controls already use: at 125, 150 and 175% text keeps its pixel row against its box at every offset, in
    a thumb drag and every frame of a wheel spring or a fling; before, it landed one device row off at most offsets. The
    whole content moves by up to half a device pixel (at 100% too), and a nested `ScrollPanel` adds its own rounded
    offset. At offset 0, and for an offset that is already whole device pixels at 100%, the picture is unchanged.
  - Clicks, hover and pointer positions, a `ComboBox` popup, a `PopupLayer`'s content, context menu, tooltip, caret and
    IME anchors, UI Automation rectangles and the paint regions follow the drawn offset, so content is found where it
    is drawn. `GetScrollOffset` and the scroll callback still report the unrounded offset.
  - What an application must check: its own controls inside a `ScrollPanel` scrolled away from 0 at 125, 150 and 175%
    are now painted at device scale; paint code that reads the scale from the device context's DPI or the world
    transform, or replaces the world transform, draws wrongly there (see the upgrade guide, "Paint scale inside
    translated controls"). A promoted control (a compositor layer) inside such content stays in the main surface
    at those scales.
