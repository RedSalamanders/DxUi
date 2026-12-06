# Theme and typography

Tree inactive selection MUST prefer the theme's `selectionText` token on the
composited `selectionInactiveFill`, consistent with Grid. The shared contrast
fallback still applies; high contrast preserves the supplied HighlightText pair.
Selected row icons and expanders follow that resolved text color.

Status: normative intended contract
Last reviewed: 2026-09-29

Implemented capabilities are listed in [capabilities.json](../../capabilities.json); requirements for pending
targets are acceptance contracts, not claims of current support.

Consumers provide colors and style tokens. Shared controls support light, dark, high contrast and reduced motion.
Outside high contrast, `MakeThemePalette` uses an alert pair the consumer supplies as given. In high contrast it uses
the user's `text` on `windowBackground` for every severity, even when application alert colors were supplied. Severity
remains available through labels and icons. Slider touch feedback uses the system Highlight (`selectionFill`), and
menu descriptions use the same system foreground as their primary label, including HighlightText on selected rows.
An alert color with zero alpha, including the
zero default, was not supplied. An unsupplied color takes its tone's default from `MakeDefaultThemePalette` (for the
theme's `darkMode`), so info, warning and error stay distinct and readable; with `highContrast`, whose system palettes
have no tones, it takes `text` on `windowBackground` instead. Contrast is measured on what paints: a fill over
`windowBackground`, its text over that fill, so a translucent supplied color is judged with the ground showing through.
A text derived for a supplied fill is the tone's text, else `text`, else pure black or white, whichever measures the
higher contrast, and always keeps the pair at 4.5:1 or better: one of pure black and white reaches 4.58:1 against any
painted color, which a lightness threshold (or near-black and near-white, down to 4.42:1 against a mid tone) does not
guarantee. A ground derived for a supplied text is the tone's fill, else `windowBackground`, else black or white,
whichever shows the text best; only a supplied text too translucent to stand out on any ground stays below 4.5:1.
`ChooseContrastingTextColor` compares linear WCAG luminance and returns opaque pure black or white, whichever has
the higher contrast. Callers composite translucent fills over their actual ground before choosing text.
`Typography::IsFontFamilyAvailable` caches answers per DirectWrite factory and family. Cache misses request an
updated system font collection. `InvalidateFontFamilyAvailability(factory)` drops that factory's answers;
null drops all answers. Hosts serialize invalidation with their font-selection queries and call it when the
selection changes, never per frame. This refreshes availability without changing retained formats or layout
automatically; the host recreates affected formats through its existing font-change path.
Retain Segoe UI typography and Fluent/MDL2/Unicode icon fallback where supported. `FontRole::Icon` is 12 DIP,
`FontRole::IconLarge` is 32 DIP, and `FontRole::HeroIcon` is 64 DIP, all on Segoe Fluent Icons with MDL2 fallback.
Configured `ControlHost::GetTextFormat(role, size, weight, alignment, paragraph, wrap, reading)` requests share the
configured role-format cache key when the size, after 1/64-DIP normalization, and weight equal `Typography::GetSpec(role)`.
Alignment, paragraph alignment, wrapping and reading direction remain in the key. Other normalized sizes and weights
remain separate. Icon, HeroIcon and IconLarge use the role-default key only when the Fluent icon family is available;
without it, the default Small fallback and explicit custom-format creation/retry paths remain intact. This alias does not
change the bounded cache capacity or its owner-paint/preparation eviction timing. The Small fallback preserves the
requested alignment, paragraph alignment, wrapping and reading direction, and reuses the matching configured Small format.
For `Label` typography overrides, `characterSpacingDip == 0` uses DirectWrite's default zero character spacing.
Measurement and painting leave a new or retained text layout at that default instead of querying
`IDWriteTextLayout1` and applying an explicit zero mutation. Nonzero spacing keeps the existing query, mutation and
failure handling. This does not replace or invalidate retained layouts, and zero spacing does not alter layout-cache
identity.
Do not add a dependency on either
application's theme record or icon assets. Preserve the original notice for any later imported assets.

Prepare changed Unicode text/layout and glyph resources outside composition. Use real font metrics and clip to
control bounds without cutting essential ink. DPI changes rebuild appropriate resources; position-only movement
does not. Transparent-target antialiasing, alpha blending, mixed scripts and narrow bounds require visual tests.

### Text antialiasing and rendering parameters

A new Direct2D device context starts at `D2D1_TEXT_ANTIALIAS_MODE_DEFAULT` with no rendering parameters bound. Direct2D
documents that default as ClearType, downgraded to grayscale on a target with an alpha channel not set to
`D2D1_ALPHA_MODE_IGNORE` ([antialias mode](https://learn.microsoft.com/en-us/windows/win32/api/d2d1/ne-d2d1-d2d1_text_antialias_mode),
[pixel formats and alpha modes](https://learn.microsoft.com/en-us/windows/win32/direct2d/supported-pixel-formats-and-alpha-modes)),
and forcing ClearType onto such a transparent target gives unpredictable results. Observed on WARP (2026-11-14,
`TestTextAntialiasDefaultsFollowTheTargetAlphaMode`): the default draws byte-identically to explicit `CLEARTYPE` on an
`IGNORE` target (the `HwndSwapChain` buffer) and to explicit `GRAYSCALE` on a `PREMULTIPLIED` target (the
`CompositionSwapChain` buffer and the embedded surface). Neither documentation nor this observation shows the default
reading the user's font-smoothing setting, so the hosts read it explicitly. The process reads `SPI_GETFONTSMOOTHING`
(off) and `SPI_GETFONTSMOOTHINGTYPE` (Standard or ClearType; ClearType when unreadable) at first use and again on every
`WM_SETTINGCHANGE` a window host receives; tests replace that value through `DebugSetFontSmoothingForTest` and never
change the real setting.

- `HwndSwapChain` keeps the default (ClearType) while the setting is ClearType and sets `GRAYSCALE` when the user turned
  ClearType off, Standard or off alike. `CompositionSwapChain` keeps the default (grayscale). The embedded host keeps its
  explicit `GRAYSCALE`. ClearType is never set on a premultiplied target.
- A window host binds `IDWriteFactory::CreateMonitorRenderingParams` for the monitor of its window. It reads them again
  after `WM_DPICHANGED`, `WM_DPICHANGED_AFTERPARENT`, a `WM_MOVE` that lands on another monitor and a font-smoothing
  `WM_SETTINGCHANGE` (`SPI_SETFONTSMOOTHING`, `...TYPE`, `...CONTRAST`, `...ORIENTATION`); other settings keep them.
- An embedded host owns no window: `EmbeddedHost::SetTextRenderingMonitor(monitor)` lets the application supply the
  monitor, and each call reads its parameters again at the next preparation. Without a monitor (the default) it binds
  no parameters, exactly as before that input existed; `nullptr` unbinds them.
- Bound parameters must suit the antialias mode: otherwise text drawing fails and puts the target in an error state
  ([`SetTextRenderingParams`](https://learn.microsoft.com/en-us/windows/win32/api/d2d1/nf-d2d1-id2d1rendertarget-settextrenderingparams)).
  Measured on WARP (`TestTextRenderingParamsCompatibilityWithAntialiasModes`): `EndDraw` returns `E_INVALIDARG` for an
  `ALIASED` rendering mode under `CLEARTYPE` or `GRAYSCALE`, for `OUTLINE` under `CLEARTYPE`, and for any mode other
  than `DEFAULT`, `ALIASED` or `OUTLINE` under the `ALIASED` antialias mode; `DEFAULT` accepts every rendering mode. A
  monitor parameter set the chosen mode rejects is replaced by a copy with the same gamma, contrast, ClearType level and
  pixel geometry and `DWRITE_RENDERING_MODE_DEFAULT`.
- The mode and parameters are applied before a frame draws and only when the setting, the monitor or the device context
  changed: a steady frame makes no `SetTextRenderingParams` call (work counter `text.setTextRenderingParams`) and creates
  no parameters (`resources.renderingParams`). A changed state repaints the whole native frame, never a dirty rectangle
  alone. The parameter set belongs to the host, not to the thread's shared graphics pool.
- With the user's setting unchanged and ClearType on, both presentation modes and the embedded host draw FX5 byte for byte
  as without bound parameters (`TestTextRenderingDefaultSettingKeepsTodaysPixels`), and the gallery's text tiles at 96,
  144 and 192 DPI equal the G1 gallery receipt; on the measured machine the primary
  monitor's parameters equal DirectWrite's defaults ([receipt](../../Measurements/PerformanceAndMotion_2026-11-13/W6.4/README.md)).
Text shortened to fit never cuts inside a grapheme cluster: a leading ellipsis (`StatusStrip` sections with
`leadingEllipsis`) chooses its cut from one layout of the dots and the text and that layout's cluster metrics, at a
cluster boundary that is also a Unicode default grapheme boundary. Wrapped text draws its glyphs, selection, caret and
hit tests from layouts of one width, the unsnapped text-box width; pixel snapping may move the drawing origin but
never the wrap width, so every part breaks lines identically at fractional scales.

RichTextEditor may override inherited body/code family and size, font-relative
line height and heading scale through its public appearance value. These values
are part of layout reuse identity and UIA font attributes. Opt-in accent links
use the supplied theme accent, including the high-contrast palette; focus dimming
uses subdued text and is disabled in high contrast. Consumer policy chooses
whether normal-theme accent/link-to-text contrast calls for persistent cues.

Optional `paragraphSpacingAfterLines` (finite 0..4) and `listItemSpacingDip`
(finite 0..256) configure semantic minimum spacing. Both absent preserve the
legacy 8-DIP gap after every box, including source-only empty caret boxes. Either
override engages collapsed minimum-gap placement: an unset paragraph option is
an 8-DIP minimum, while actual intervening blank-source line-box heights contribute
to the requested gap. One separator must not stack another full paragraph
margin; additional source blank lines keep their full, distinct geometry. A
nominal body line uses body font/line metrics, excluding larger headings and
inline objects. List minima apply at new-item transitions, including nested
entry and following outer siblings; continuation paragraphs retain paragraph
spacing. Table row/cell padding is unchanged. Values are validated and included
in preparation/reuse identity; Source/v0 placement, exact ACPs, source selection,
empty/container/trailing caret sites and undo/redo remain unchanged. No consumer
may implement these gaps by rewriting source or displacing local glyphs.

Spacing is measured between complete prepared content frames. A DirectWrite
hit-test caret can be inset and shorter than its line box; its bottom is not
the paragraph bottom. Geometry oracles use complete frames or equal-font
caret-top advances against an independently specified line advance. Public
semantic bounds are viewport-clipped, so frame-gap assertions must also prove
that the queried frames are fully visible.

The extracted MotionPolicy resolves immediately to the target when reduced motion is enabled and otherwise keeps
the caller's animated progress. Shared controls paint with consumer-supplied theme tokens; text shaping and control
rendering are implemented in DxUi.lib. Pending work is consumer integration, not another library extraction.

### Motion core

Status: implemented (performance and motion plan item W5.1, 4 December 2026) as a private facility; no control uses it
until W5.4 converts them, and the hand-rolled transitions keep their contracts until then.

`Detail::MotionValue` (`src/Support/Motion.h`, at most 24 bytes) is one animated scalar named by a design-system token
([tokens](../DesignSystem/tokens.json), `motion`). A spring token (`spring.micro`, `spring.control`, `spring.spatial`)
follows the closed form of its damping regime: `omega = 2 pi / response`, under-damped, critical or over-damped by its
damping ratio. A timed token (`curve.page`, `curve.fade`, `curve.loop`, `curve.blink`) plays a CSS `cubic-bezier` or
`steps(n, jump-start | jump-end | jump-none | jump-both)` over its duration, repeated a finite number of times or forever,
optionally alternating. The cubic-bezier solver (Newton's method with a bisection fallback, within `1e-9` of the input
progress) also serves `EvaluateEasing`.

- Time is microseconds on the host's animation clock (`ControlHost::GetAnimationTickMs` times 1,000 at the public `Tick`
  boundary). A value is a pure function of that time and its last start or retarget, so samples at any frame rate agree
  at shared instants; tests inject the clock through `DebugSetAnimationClockForTest` natively and `AdvanceAnimation`
  embedded.
- Every time comes from one monotonic host clock and every call is made on the owning thread. A retarget or token change
  at an instant earlier than the motion's start (inside a delay) acts at the start instant, so the rest of the delay is
  kept and a motion never moves back in time.
- A retarget keeps value and velocity continuous (C1): a spring continues from them; a moving timed value takes a cubic
  Hermite segment from (value, velocity) to (target, 0) over the token's duration, and one at rest plays its curve. The
  velocity carried into the Hermite segment is limited to `|v0 T| <= 3 |target - x0|` (the Fritsch-Carlson bound with an
  end tangent of 0): toward the target the segment is monotone and never passes it; away from it the segment goes back past
  its start by at most `7/25 |target - x0|` and never passes the target. Where the limit does not bite the velocity is
  exactly continuous. A timed retarget to the value the motion has at that instant lands at once. A spring's own velocity
  is never limited; its overshoot is the token's damping. A target equal to where the motion
  ends (its start, for an even alternating count) keeps the motion, and two retargets at the same instant give the motion
  the last one alone gives. A start may be delayed (it holds its start value), and members of a staggered group are
  delayed by `index * stagger`.
- A value's spec is fixed between two starts. Changing it in flight (`SetToken(token, now)`, a retarget with a new token
  or a second spec) samples the motion with the old spec and continues with the new one from that value and velocity,
  under the same limit when the new spec is timed. A velocity read from a timed motion and handed to a spring is limited
  to `omega |target - x0|`, the largest a critically damped spring absorbs without passing its target (a curve's slope has
  no bound where its time axis stands still, as `cubic-bezier(0, 0, ...)` at its start): toward the target an under-damped
  token passes it by a few percent of the remaining distance, and pointing away the value goes beyond its start by at
  most about a quarter of the distance. A token change during a delay keeps the delay.
- A non-finite target, start or velocity snaps the value to its last finite target (0 when it never had one); it asks for
  no frame.
- A spring lands on its target at its settle bound `t_s` for the tolerance `settleEpsilon`: the last instant at which
  `|x| = eps`, found on the descending side of the last hump of `|x|` whose peak exceeds `eps` by a bracketed Newton
  iteration that keeps the upper end of the bracket, so `|x| <= eps` for every `t >= t_s` and `t_s` exceeds the crossing
  by less than a hundredth of a microsecond before rounding up to the microsecond. The closed forms `ln((|A|+|B|)/eps)/(zeta
  omega)` under-damped, `2 ln((|A| + 2|B|/(e omega))/eps)/omega` critical and `ln((|C1|+|C2|)/eps)/|r1|` over-damped only
  bracket the search; the bound is continuous across `zeta = 1`. A finite curve lands at the end of its last iteration
  (where it began, for an even alternating count); a loop never lands. A landed value is at rest and its frame-schedule
  need is none.
- The frame schedule ([frame schedule](../Rendering/Rendering_Win32Host.md#frame-schedule)): a moving value needs every
  frame, a delay or a `steps` curve needs one deadline (the delay's end, the next instant its step can change), and a
  value at its settle instant needs that frame to land. `SettleUs` names the instant a transition settles, as tagged
  unseen motion does.
- Every start, retarget and advance consults `MotionPolicy`: under reduced motion a value lands on its target at once,
  a loop rests, and nothing asks for a frame. Sampling and `NextWake` take no policy: a value moving when reduced motion
  turns on asks for one more frame, and the `Advance` of that frame lands it.
- `Detail::MotionSequence` chains at most four segments inline; each starts at the instant the previous one landed, so the
  chain is the same at every frame rate. Played on a moving value, a first segment without a delay is a retarget with its
  token (value and velocity kept); one with a delay starts at rest from the current value and holds it through the delay.
  Neither type allocates.
- `Restart(target, now, policy, token)` starts `token`'s curve from the value the motion has now, with no velocity (W5.2:
  the channels of a color moving into a looping or steps token run that curve together); two restarts at one instant
  give what the last one alone gives. `SampleUnlanded` samples a spring's closed form without the settle solve, for a
  caller that keeps its own landing instant, and `RetargetUnlanded(target, now, policy, token)` retargets from that
  unlanded state (a spring past its own settle instant continues from its closed form, not from its target).

### Animated colors

Status: implemented (performance and motion plan item W5.2) as a private facility; controls adopt it in W5.4. The 172
static `BlendColor` derivations of the theme resolvers are not animations and keep `BlendColor`, which still lerps the
gamma-encoded components and alpha straight.

`Detail::MotionColor` (`src/Support/Motion.h`, at most 128 bytes) is one animated color: four `MotionValue`s, one per
channel, the exact target, the instant it lands and the space the channels move in. It never allocates.

- Channels are premultiplied: `(r*a, g*a, b*a, a)` in gamma-encoded sRGB, or `(L*a, A*a, B*a, a)` in OKLab (Ottosson's
  matrices, float math, no table). A brush takes the straight color: the channels divided back by alpha; an alpha at or
  below zero gives transparent black, and every component is clamped to `[0, 1]` (a spring may overshoot). A transparent
  end is all zeros, so a fade from or to transparency keeps the other end's components at every instant: no dark fringe.
- A pair moves in OKLab when the deltaE_OK between its premultiplied-sRGB midpoint and its premultiplied-OKLab midpoint
  exceeds `motion.color.perceptualThreshold` (0.02, the just-noticeable difference in deltaE_OK), otherwise in
  premultiplied sRGB. The space is chosen only when the color starts from rest, for the pair (rest color, new target);
  while it moves it keeps its space whatever the new target, so no moving state is converted between spaces. Each channel
  retargets through `MotionValue::Retarget` (value and velocity continuous, under the core's velocity limits; two
  retargets at one instant give what the last one alone gives). Consequence: a near pair in flight retargeted to a far
  color finishes in premultiplied sRGB, as `BlendColor` would; its next start from rest takes the perceptual path again.
- A looping, repeating, alternating or steps token restarts every channel from where it is with no velocity, so the color
  loops or steps as a whole; a steps color waits for its jumps (`NextWake` gives the next one).
- A color lands as a whole, at the latest instant any of its moving channels would land alone (a spring channel's settle
  bound depends on its amplitude), computed once when it is retargeted; until then every channel follows its closed form
  with no settle solve, so the premultiplied channels keep their exact proportion to the end and a frame solves nothing. At
  rest a color samples exactly its target, and a retarget to that target changes nothing. A retarget in flight to the target
  it already has, under the same token, keeps the motion.
- The target is always finite: a target with a non-finite component lands a moving color on its last finite target and
  changes nothing at rest.
- Under reduced motion a retarget lands at once.
