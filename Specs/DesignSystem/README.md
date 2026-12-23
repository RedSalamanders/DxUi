This directory is DxUi's design system and is versioned in Git with the library. It contains the [tokens](tokens.json), [theming guidance](Theming.md), and a guideline and static preview for each catalog control under `components/`. The [harness-generated gallery](../../docs/gallery/README.md) contains the authoritative rendered captures. Update the affected files together and commit them with the library change.

DxUi is a Windows C++ retained-control library drawn with Direct2D and DirectWrite. Its look is quiet, Fluent-adjacent Windows chrome: neutral surfaces, one blue accent, 4 DIP corners, 1 DIP hairlines and a two-stroke keyboard focus ring. Every value here is a DIP (device-independent pixel) and maps 1:1 to a field of `ThemePalette` or a `k…Dip` constant.

## Themes and where colors come from

- Paint only with the palette roles. Controls never hard-code a color; they read `ThemePalette` fields, named here exactly as in `DxUi.h` (`windowBackground`, `selectionFill`, …).
- **Light** and **Dark** are the built-in palettes (`MakeDefaultThemePalette(dark)`). **High contrast** and every app theme are *derived* by `MakeThemePalette(ThemeColors)` from 11 consumer colors: background, text, selection fill/text, accent and three alert pairs. The high-contrast values here are the library's own gallery theme (black ground, white text, `#003b80` selection, yellow accent).
- **Rainbow** is a mode, not a palette: with `rainbowMode` on, Grid/Tree rows and menu selection take a hue from a stable hash of the item (saturation 0.24/0.32, value 0.97/0.34 for row tints). Never use rainbow tints to carry meaning.
- DxUi owns no theme files or keys. Applications map their own theme onto these roles, either through `ThemeColors` or by overriding palette roles; the Theming section lists which roles each path feeds and which keep library defaults. Set `dark` from the resolved colors, not the theme's base.
- Treat `accentHover` and `accentPressed` as derived: the library shifts `accent` in Oklab lightness (+8%, then −12% on light bases / +16% on dark bases). Override `accent` and recompute; don't set the variants by hand.

## Color usage rules

- Grounds: `windowBackground` for the page, `surfaceBackground` / `cardBackground` for tiles and panels, `overlayBackground` for menus and popups, `headerBackground` for grid headers, menu bars and tab strips.
- Text: `text` on every ground; `subduedText` for captions, units and accelerators; `disabledText` only for disabled controls (it is deliberately below 4.5:1).
- Selection: `selectionFill` carries `selectionText`. When a list loses focus, switch to `selectionInactiveFill`; Grid prefers `selectionText` and Tree prefers `text`, retaining that color at 4.5:1 or falling back to pure black or white against the composited row fill. High contrast preserves supplied `selectionText`. Tree's focused-row ring also resolves against the actual row fill, including selection and rainbow tints. Hover and press are translucent washes, `hoverFill` and `pressedFill`, laid over whatever is below.
- Controls: Buttons use `buttonFill` / `buttonBorder` → `buttonHotFill` → `buttonPressedFill`. Inputs use `inputFill` / `inputBorder`, and paint `focusStroke` as the border when focused.
- Primary actions: `buttonPrimaryFill` is a blend of `buttonFill` and `selectionFill` (a pale blue in light). Its caption is `buttonPrimaryText`, which is `selectionText` only when that reaches 4.5:1 — otherwise `text`. Keep this rule when adding accents.
- Status: pair `infoFill`/`infoText`, `warningFill`/`warningText`, `errorFill`/`errorText`, and always include a word ("Info", "Warn") or glyph — never color alone. An app theme that supplies no alert colors keeps the default tones; a high-contrast one, like the gallery's input, gets `text` on `windowBackground` for all three.
- Tooltips invert the theme: `tooltipBackground` is near-black in light and near-white in dark.
- Known gaps, kept exact from the source: the 1 DIP control outlines `border`, `buttonBorder` and `inputBorder` sit around 1.6–2:1 against their grounds. The focus ring, not the outline, is the accessible boundary.

## Focus, states and motion

- **Keyboard focus** draws two strokes: an outer 2 DIP stroke in `focusStrokeOuter`, 2 DIP outside the control, and an inner 1 DIP stroke in `focusStrokeInner`, 1 DIP outside it. The corner radius grows by the offset. Focus chrome appears only for keyboard-originated focus, and always in high contrast.
- **Pressed** buttons shift their caption 1,1 DIP. **Disabled** controls use `buttonDisabledFill` and `disabledText` and drop the outline.
- **Durations**: the state changes of Button, Toggle, Checkbox, RadioButton, Slider, ProgressBar, ThroughputGraph, PageIndicator, TabControl, Splitter, NumericStepper, ColorSwatch and ColorPicker have no duration of their own: they move on the `spring.*` and `curve.*` tokens of the motion section below, and each control's guideline names its tokens. Page transition 250 ms (`curve.page`), its connected element flying on `spring.spatial` (the transition lasts until it lands); a wheel notch's scroll and the rubber band's return to the edge on `spring.spatial` (a fling decays exponentially) in `ScrollPanel`, `Grid`, `Tree` and the rich text editor; `StackPanel` layout glide (opt-in) on `spring.spatial`; render effects (`SetRenderTransform`, `SetOpacity`, `SetClip`) on the token the caller names (`PropertyMotion`); indeterminate progress sweep 2 s (`curve.loop`); tree expansion and collapse on `spring.spatial` (drawn without overshoot, landing at its first arrival, about 283 ms at any row count); the `Expander`'s reveal on `spring.spatial`; controls that have not moved onto the tokens yet keep their own: tree expander 240 ms, grid sort glyph and scroll bar hot colour 140 ms, menu slider item 160 ms; menu cascade delay 400 ms; tooltip delay 500 ms (display 5 s); caret blink at the user's blink time (530 ms by default) until the caret timeout, steady when read-only or under reduced motion.
- **Easing**: FastDecelerate `cubic-bezier(0, 0, 0, 1)` for entrances, PointToPoint `cubic-bezier(0.55, 0.55, 0, 1)` for moves. Pages enter +24 DIP and leave −12 DIP.
- **Reduced motion** follows `SPI_GETCLIENTAREAANIMATION`. When it is on, the theme's `reducedMotionForm` says how. Under `Remove`, the default, every animation resolves immediately to its target, and the indeterminate progress segment rests centered. Under `Reduce`, which an application selects, a color or an opacity that changes in place keeps its fade on its own token, also where the same change moves a size beside it (the `Slider`'s thumb, the `Toggle`'s knob on hover and press), and a page change of `PageHost` and of `TabControl` is a cross-fade in place on `curve.fade` (140 ms), with no slide and no connected flight; everything that moves in space (a place, a size, a turn, a glide, a scroll) resolves immediately, and loops rest as under `Remove`. The checked colors of `Toggle`, `Checkbox` and `RadioButton` fade under `Reduce` on `spring.micro`, while the knob, the dot and the marks resolve immediately. A child added to a `StackPanel`, `FlexPanel` or `FormPanel` whose layout transition is on fades in on `curve.fade` at its final place and size; the other children are at their places at once, and a removed child is gone at once, since its picture lies under the children that take its place.

## Motion

The `motion` group of the tokens names the shared motion system. Controls move onto it item by item (plan `W5.4`): the controls named under Durations above have moved; for the others (Grid, Tree, ComboBox, the menus, TextField, the tooltip, scroll bars, carets) the durations and easings above stay their contract until they do. Scrolling, the Tree's expansion, page transitions, the StackPanel glide and render effects already move on the tokens, as Durations says.

- **Edge fades.** A `Grid` or `Tree` fades content scrolled past its top or bottom edge into its background over `scroll-edge-fade` (16 DIP, `ThemePalette::scrollEdgeFadeDip`): 8 solid bands from 0.85 opacity at the edge, growing with the distance scrolled past. High Contrast paints none.
- **Loading rows.** A `Grid` row whose data has not arrived shows placeholder bars in the row's text colour over its fill (see the Grid guideline), never before 150 ms of waiting, so quick data shows no flash; the bars of a row still loading pulse slowly (`curve.loop`), a failed row's do not.

- **Springs for anything that follows input or a value.** `spring.micro` (150 ms response, critically damped) for hover, press and focus washes; `spring.control` (300 ms, damping 0.86) for thumbs, knobs and indicators; `spring.spatial` (450 ms, damping 0.78) for panels and rows that travel. A spring that is redirected keeps its position and its speed, so a change of mind never jumps or restarts.
- **Curves for fixed choreography.** `curve.page` (250 ms, FastDecelerate) for page entrances, `curve.fade` (140 ms, PointToPoint) for fades. A curve that is redirected mid-flight blends from its current speed to rest at the new target over its duration. The speed it carries is capped at what that blend can absorb (speed times duration at most three times the remaining distance), so a redirected curve never passes its new target, and when it was heading away it drifts back past where it was redirected by at most 28% of the remaining distance; below the cap the speed carries over unchanged. Springs carry their speed uncapped: their overshoot is the token's damping.
- **Changing the token of a moving value** (or its spec) continues from its current position and speed under the new token; nothing jumps.
- **Loops and blinks** take their phase from the clock: `curve.loop` (2 s, linear) never settles, `curve.blink` (530 ms off, 530 ms on) wakes only at each flip.
- **Stagger** group members by `stagger` (30 ms) per index; **sequence** at most four steps, each starting the instant the previous one lands.
- Motion looks the same at every refresh rate: a value is a function of time, never of the frames drawn. A value at rest, landed within `settleEpsilon` of its target, asks for no frame.
- **Colors move premultiplied**, so a fade from or to transparency never darkens. A pair whose sRGB midpoint is visibly off its perceptual midpoint (more than `motion.color.perceptualThreshold`, deltaE_OK 0.02) moves in OKLab: a light neutral turning into the accent, for example, keeps its brightness and hue instead of dulling halfway.
- **Reduced motion** lands every motion on its target at once and asks for no frame under the `Remove` form. Under the `Reduce` form fades keep their token and ask for frames until they land; movements and loops land or rest as under `Remove`, by what they move, whatever their token (Reduced motion, above).
- **One motion per state change.** A control's state change starts one motion on one token; a second change before it lands retargets that motion from the value and speed it shows, it never starts another beside it. Nothing is held at rest: a control whose motions have all landed holds no motion state and asks for no tick.
- **High Contrast** draws the system colours. No frame shows a colour between two system colours there, under any form of motion. A hover, press, focus, selection or highlight change lands on its first frame, with the small size it carries. What travels (a knob, a mark being drawn, an indicator, a page) still travels under full motion, with its colours at their end from the first frame. A whole picture that appears or goes (a tooltip, a page's cross-fade, an opacity) still fades.
- **The first paint**: a control moves only once it has been painted through the library's paint walk; a state set before that, while the control is hidden by its own flag, or while it is disabled, lands at once.

## Typography

- Use Segoe UI Variable, with the optical family chosen by size: **Small** at 12 DIP and below, **Text** from 12 to 32 DIP, **Display** at 32 DIP and above. If Segoe UI Variable is missing, fall back to Segoe UI. Monospace is Consolas.
- Styles map 1:1 to `FontRole`. `Body` (13 DIP) is the default for every caption. Rows use `ListItem` (12), accelerators and badges use `Small` (11), group captions use `BodyStrong` (14/20), and headings use `Subtitle` (20/28), `Title` (24), `TitleLarge` (40/52) and `Display` (68/92). `Header` is deprecated.
- Line height comes from real DirectWrite metrics, not a fixed leading. Never clip or ellipsize a label to make it fit; size the control to the measured text. The gallery exercises French captions for this reason.
- Write captions in sentence case with no terminal period ("Include hidden", "Show hidden files"). Menu accelerators read like "Ctrl+Enter".

## Spacing, size and shape

- DxUi has no global spacing ramp. The recurring steps are `space-2`, `space-4`, `space-6`, `space-8`, `space-10`, `space-12`, `space-16` and `space-24`, and each token lists the control metrics it covers. Copy a control's own metric rather than rounding it to a step (5 stays 5).
- Rows are `row-height` (28). Headers, tab strips and steppers are `header-height` (32), and the MenuBar is `menubar-height` (30). Compact density scales grid rows by 0.82. For touch, raise popup rows to `touch-row` (48). Never shrink a hit target for density.
- Opt-in forms use `space-6` between text/editor parts and `space-12` between beside-label lanes, rows and columns. Their default editor preference is 180 by 32 DIP with at least 48 DIP width; beside-label columns retain at least 108 DIP. These geometry limits do not replace a product's hit-target or responsive policy. Descriptions and textual errors use `Small`; fixed actions stay outside the form body.
- Corners: `radius-sm` (4) is the default for buttons, fields, menus, popups and tooltips. Tabs and tags use `radius-tab` (5), Selector buttons and Modern combos use `radius-md` (6), overlay cards and toggle rows use `radius-lg` (8), and the toggle track uses `radius-pill`.
- Every outline is `stroke-hairline` (1 DIP). It is drawn in whole device pixels, at least one (`max(1, round(scale))`:
  one pixel at 100% and 125%, two at 150% and 175%), on pixel centres inside the pixel-snapped outline, so it never
  spreads over two pixels at partial alpha. The same holds for separators, slider ticks, button chrome and
  the borders and rims of popups and menus. Focus rings, glyph strokes, carets, text underlines, hatch and
  chart lines, and rich text and diagram content are exempt and keep their own widths.
- Elevation is reserved for overlays. Menus use `shadow-menu` and ComboBox popups use `shadow-popup`, with acrylic variants for the Acrylic material. Panels and cards stay flat with a `borderDefault` hairline.
- Overlay materials are Solid (default), Mica, MicaAlt and Acrylic, with backdrop blur 28, 34 and 40 respectively (tokens `material-*`: blur and backdrop opacity per theme).
- A blurred overlay shows the content behind it as it is now: an in-window overlay (the ComboBox list) blurs the view's own surface in every frame, and a menu popup window takes DWM's transient backdrop, so DWM draws its border, corners and shadow and no rectangle of backdrop shows around it. Pick Solid when the content behind would compete with the overlay's text; High Contrast always draws Solid.

## Iconography

- Draw glyphs from **Segoe Fluent Icons**, falling back to Segoe MDL2 Assets and then to Unicode. Sizes are `Icon` (12), `IconLarge` (32) and `HeroIcon` (64).
- Glyphs in use: ChevronDown U+E70D (fallback ▾), ChevronUp U+E70E (▴), ChevronLeft U+E76B (‹), ChevronRight U+E76C (›), CheckMark U+E73E (✓), RadioBullet U+F137, Cancel/clear U+E711, RevealPassword U+E7B3. Grid treats any U+E000–U+F8FF character as an icon glyph.
- DxUi distributes **no font, icon-font, logo or image files**. The fonts are the system's own. There is no logo, so the name is set in plain type.

## Rendering and captures

- Every screenshot in [`docs/gallery`](../../docs/gallery/README.md) was produced by the test harness (`gallery.ps1 -PublishDocs`), never by desktop capture. Each sheet shows all 35 controls in one theme, on a 1600 DIP canvas with 7 columns, a 24 DIP margin and a 10 DIP gap.
- The component previews in this system are static HTML renditions of the Direct2D controls. Where they differ, the gallery captures are authoritative.
- Every one of the 35 catalog controls has a guideline and a preview. A new control is not complete until it has both, alongside its `docs/controls.md` entry and gallery tile.
