- Crisp geometry (plan item W5.13): hairlines sit on whole device pixels, and text keeps its pixel row while it slides.
  - A control outline, a separator and the other 1 DIP borders are now 1 DIP rounded to whole device pixels, at least
    one (one pixel at 100% and 125%, two at 150% and 175%), drawn inside the pixel-snapped outline at full coverage
    instead of a 1 DIP stroke centred on the edge, which spread over two pixels at partial alpha. Every outline
    therefore sits half a pixel further in than before, and an opaque fill under an opaque border stops under the
    stroke so its corners show no fill colour outside the border. This covers `DrawRoundedRect` (buttons, text fields,
    cards, check boxes, combo boxes, tooltips and the other rounded outlines), `Separator`, the tab shape and the
    `TabControl` content border and header divider, the split `Button` and `ComboBox` dividers, the `Grid` outline,
    header line and column and row separators, the theme preview swatches, the color picker field and hue strip, and
    menu separators. The `Grid` paints inside its pixel-snapped bounds, with its outline drawn last.
  - A shape whose border has its fill's colour is now its snapped rectangle alone, 1 DIP smaller than before (0.5 DIP
    per side), so it is its stated size: the `ProgressBar` track (2 DIP, was 3), the `ComboBox` focus accent (3 DIP,
    was 4), the `Tree` reorder marker (2 DIP, was 3), and the `CheckBox` and `RadioButton` hover pill and the toggle
    row fill (inset 1 DIP from the bounds, was 0.5).
  - Popup, menu and button rims follow the same rule: the overlay material's outer border, inner border and top rim,
    the shared transient surface's border (2 DIP in high contrast) and inner rim, the `Button` chrome border and split
    divider, the `Slider` tick marks and the menu slider thumb border. A border rectangle narrower or lower than two
    border widths is filled with the border colour.
  - A render transform that is a pure translation now moves its subtree by whole device pixels vertically in every
    frame, so text no longer shimmers against its box while it slides; horizontal motion is unchanged and lands
    exactly on its target. A rotation or a scale on its own is drawn as before. Hit testing and UI Automation follow
    the drawn position. At 125%, 150% and 175% such a subtree is drawn at 96 DPI with the display scale in its
    transform, so its text keeps its pixel row against its box in every frame too (before, it was one pixel off in
    about a third of the frames of a slow slide). This holds at rest under a static translation too; where that
    translation is whole DIPs the pixels are the same as before (colour emoji can differ by a few levels), and
    elsewhere the text is drawn on its row and so differs from before. A translated control inside a scaled or rotated
    ancestor is drawn as before, and without a render transform nothing changes. Inside such a subtree a rotated
    control is drawn as before, but a scaled one is antialiased differently, its text above all (measured at 1.5:
    up to 1,490 pixels by up to 169 levels a channel, no shape moved by a pixel); skew was not measured. An
    application's paint code must take
    the display scale from `ControlHost::GetPaintScale`, never from the device context's DPI (96 inside such a
    subtree); the `Grid`'s icon delegate keeps getting a context at the surface's DPI. A `PageHost` transition inside
    a sliding subtree now keeps its page's text on its row against its card too (before, it moved by a row in up to 35
    of 40 frames at 175%).
  - New `ControlHost::GetPaintScale()`: the device pixels per DIP of the surface being painted, exact also at an
    embedded view's fractional DPI (141.3 / 96, where `GetDpi()` gives 141), and the same inside a translated subtree.
    Paint code sizes bitmaps and snaps lines with it; `GetDpi`, `DipsToPixels` and `PixelsToDip` are unchanged.
  - A `PageHost` transition that starts inside a translated subtree at 125%, 150% or 175% now draws its first frame
    like the next ones: before, the frame that made the transition's pictures could show the incoming page enlarged
    by the display scale, seen when a page change interrupted a running transition.
  - Inside such a subtree a page a `PageHost` transition paints live keeps its size below a rotated parent (before,
    it was drawn the display scale too small under a quarter turn) and its text on the row it has at rest.
  - `DrawButtonChrome` called by an application's paint code without a host now draws its border on whole device
    pixels inside a translated subtree too (before, it blurred over two pixels there at 125%, 150% and 175%).
  - A render transform that is a pure translation now moves its subtree by exactly its value also when it is composed
    about the control's centre: before, at 125%, 150% and 175% a move of one pixel landed up to 0.000023 pixels off
    horizontally, so rounded corners, the caret and a toggle's knob differed by a level or two from the same control at
    rest moved by that pixel.
  - The `Grid` draws its outline on every paint, also one that a data change ends early; its row focus ring starts
    inside the two-pixel outline at 150% and 175%, and its row fills stop on whole device pixels so they no longer
    cover part of the separator above them.
  - The `Grid`'s scrollbar thumbs stay inside its outline: each is kept one border width plus its inset from the
    outline's outer edge, so a thumb is one border width narrower (or shorter) than before at every scale, 100% and
    200% included.
