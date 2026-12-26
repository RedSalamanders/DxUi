# Motion polish: what transitions.dev shows and DxUi lacks, 24 December 2026

Status: ACTIVE — **planned, nothing started.** It runs after performance and motion part 2
([pull request 418](https://github.com/RedSalamanders/DxUi/pull/418)) is merged and after `SIM1` and `SIM2` of the audit
simplifications. No item starts on a `main` that lacks that branch, but for the application parts of `MP17`. Six decisions
are the developer's ([below](#decisions-for-the-developer)). A ticked item is implemented; an unticked item is not.

- **Goal**: close the visible gaps between DxUi's motion and the [transitions.dev library](https://transitions.dev/library.html),
  without a second motion system and without repeating what part 2 built.
- **Required by the developer** (24 December 2026): every application has a "Reduced motion" setting. It does not stop
  everything: it brings motion down to a minimum that stays pleasant and is not noticed as motion (`MP17`).
- **Studied**: [Jakubantalik/transitions.dev](https://github.com/Jakubantalik/transitions.dev) at `1a8bed272` (24 December
  2026): the 66 transitions of its library page, the recipes of the 51 free ones, its motion rules and its table of what
  moves in each state of each component. The 15 Pro recipes were not opened; those are judged from their card alone.
- **DxUi as read**: the part 2 branch at `261749230` (24 December 2026). `main` has less motion than this plan assumes.
  By reading only: nothing was built or run for this plan.
- **Why a plan of its own**: part 2 is closing, on a branch another session edits; this is new scope on top of it.
- **Owning contracts**: [controls and layout](../../UI/UI_ControlsAndLayout.md),
  [theme and typography](../../UI/UI_ThemeAndTypography.md), [design system](../../UI/UI_DesignSystem.md),
  [input and accessibility](../../UI/UI_InputAndAccessibility.md), [Win32 host](../../Rendering/Rendering_Win32Host.md),
  [performance and resources](../../Core/Core_PerformanceAndResources.md) and
  [validation](../../Testing/Testing_Validation.md).
- **Coordinated plans**: [part 2](../Done/PerformanceAndMotionPart2_2026-12-13.md) and [part 1](../Done/PerformanceAndMotion_2026-11-13.md),
  whose item numbers (`W5.4`, `FX11`) are used here. On the part 2 branch and not yet on `main`:
  `AuditSimplifications_2026-12-22.md` (`SIM1`, `SIM2`), `OlderFaultsFollowUp_2026-12-23.md` (`F10`, `F11`),
  `MotionTestGapsFollowUp_2026-12-23.md` (`D11`), `ScrollRectangle_2026-12-24.md` and
  `PerformanceAndMotionCompositor_2026-12-22.md` (on hold).

## Result of the comparison

DxUi already has the hard part: one motion core with springs that keep their speed when redirected, two forms of reduced
motion, High Contrast rules, no allocation in a motion frame, and a catalog test with a row per state change. It is
stronger there than the CSS recipes. What it lacks is choreography. The five gaps a user sees most:

1. **Popups appear and vanish at once.** The `ComboBox` list, menus and submenus have no opening motion (part 1 named it
   in `W5.4`; part 2 recorded it as not built).
2. **Every motion runs at the same speed in both directions.** A press answers as slowly as it releases, and a mark leaves
   as slowly as it arrives.
3. **The keyboard highlight and the focus ring fade.** With an arrow key held, up to four rows are lit at once behind the
   current one.
4. **Content changes in place are cuts.** A `Label`, a `Button`'s glyph, a status section, a validation message and a
   loaded row replace the old content between two frames.
5. **Items that appear, leave or grow are cuts**, outside the panels that opted into `W5.5`.

| Verdict | Count | Transitions |
| --- | --- | --- |
| DxUi has it | 7 | Page side-by-side, Tabs sliding, Accordion, Toggle, Progress bar, Pagination, To-do reorder |
| DxUi has it, an item tunes it | 7 | Checkbox check, Radio (`MP1`); Button press and hover (`MP1`); Focus ring (`MP2`); Tooltip (`MP5`); Skeleton reveal, Table sort reorder (`MP8`) |
| Missing, an item adds it | 10 | Menu dropdown (`MP3`, `MP4`); Text states swap, Icon swap, Number subtle change, Copy to clipboard (`MP6`); Error state shake (`MP7`); List row enter and exit (`MP8`); Chip add and remove (`MP9`); Card resize (`MP10`); Magnetic slider (`MP12`) |
| Needs a new control or API, to decide | 9 | Modal, Panel reveal, Drawer / sheet (`MP14`); Button loading, Spinner, Success check (`MP15`); Toast, Banner stacking, Notification badge (`MP16`) |
| Not adopted | 33 | 18 free and the 15 Pro ones ([reasons](#not-adopted)) |

### Speeds compared

A spring's response and a CSS duration cannot be compared as numbers. This table gives the time to cover 50 % and 90 % of
the way, computed from the curves (`spring.micro` is a 150 ms response at damping 1; the CSS curve is
`cubic-bezier(0.22, 1, 0.36, 1)` unless said).

| Change | transitions.dev, ms | DxUi today, ms | Proposed, ms |
| --- | --- | --- | --- |
| Press down | 11 / 30 (80 ms) | 40 / 93 `spring.micro` | **20 / 47** `spring.quick` |
| Release | 20 / 56 (150 ms) | 40 / 93 | unchanged |
| Hover in | 16 / 45 (120 ms) | 40 / 93 | **20 / 47** `spring.quick` |
| Hover out | 26 / 75 (200 ms) | 40 / 93 | unchanged |
| Tooltip shows | 51 / 111 (150 ms, ease-out) | 39 / 65 `curve.fade` | unchanged |
| Tooltip hides | 17 / 37 (50 ms, ease-out) | 39 / 65 `curve.fade` | **20 / 47** `spring.quick` |
| Check mark drawn | 46 / 131 (350 ms) | 74 / 154 `spring.control` | unchanged |
| Check mark removed | 20 / 56 (150 ms) | 74 / 154 `spring.control` | **40 / 93** `spring.micro` |
| Radio dot leaves | 11 / 30 (80 ms) | 74 / 154 `spring.control` | **40 / 93** `spring.micro` |
| Tab indicator | 33 / 94 (250 ms) | 107 / 208 `spring.spatial` | **74 / 154** `spring.control` |
| Page change | 33 / 94 (250 ms) | 31 / 130 `curve.page` | unchanged |
| Popup opens | 33 / 94 (250 ms) | 0 (a cut) | **39 / 65** fade, **31 / 130** travel |

One new token covers it: `spring.quick`, a response of 75 ms at damping 1, class `Fade`, settled after 110 ms.

## Rules this plan adopts

To be written into the design system by `MP13`, each as its item lands. The first four change what DxUi does today; the
fifth is new for most applications.

1. **In is quick, out is quiet.** An answer to the user (press, hover, open) starts fast. A departure is no slower than
   the arrival, travels less and never overshoots.
2. **The keyboard is instant.** A highlight or focus moved by a key is drawn at its end in that frame.
3. **A surface comes from what opened it**, by a small travel from its anchor's edge, and its state (open, hit test,
   keys, UI Automation) is final at the call.
4. **Repeated openings do not repeat the show.** Moving from one tooltip, menu or submenu to its neighbour draws the next
   one at once.
5. **Reduced motion is felt, not seen.** Every application has that setting. With it on, nothing travels, grows, turns or
   loops; a change is softened by a short fade in place, over in 140 ms at most.
6. **Never animated**: typed text, the caret, a scroll the user drives, a window resize, a first paint, a theme change,
   validation at each keystroke, a value that changes more than once a second.

## Decisions for the developer

Each item says which decision it waits for. The recommendation is what the item describes.

| Decision | Question | Recommendation |
| --- | --- | --- |
| `MPD1` | Land the keyboard highlight and the focus ring at once? It reverses part of what `W5.4` built and changes the catalog rows of ten focus rings, three field frames and four lists. | Yes: keys at once, pointer hover keeps its fade. |
| `MPD2` | Popup opening motion on for every application, with no setter? | Yes. Windows' own setting and each application's (`MP17`) reduce it to a short fade. |
| `MPD3` | Content swaps opt in, or on by default? | Opt in, per control: a default would animate every label an application updates. |
| `MPD4` | Build the presentation of in-window dialogs and sheets on `PopupLayer` (`MP14`)? | Only when a consumer names a use. |
| `MPD5` | Build the busy `Button` and a progress ring (`MP15`)? Part 1's `A14` keeps new controls out. | Busy `Button` yes; the ring with the first consumer that asks. |
| `MPD6` | Build toasts (`MP16`)? Same `A14`. | Not now. |

## Order of work

`SIM1` merges six copies of the four-slot highlight and `SIM2` the two row glides, so `MP2` and `MP8` are then written
once instead of six times and twice. Two items that edit the same source file do not run at the same time. Each wave ends
with one proof round on its merged tip. Sizes: S is one source file and its tests, M a few files, L a path of the host or
of both hosts.

| Wave | Items | Main files | What the user sees |
| --- | --- | --- | --- |
| 1 Setting and speed | `MP17`, `MP0`, `MP1`, `MP2` | `Theme.cpp`, `Motion.*`, `ControlMotion.h`, `Controls.cpp` | Every application has a "Reduced motion" setting; controls answer sooner; keys never trail |
| 2 Popups | `MP3`, `MP4`, `MP5` | `ComboBox.cpp`, `Menu.cpp`, `WindowHost.cpp` | Lists, menus and tooltips open and leave with motion |
| 3 Content | `MP6`, `MP7`, `MP11` | `Controls.cpp`, `Forms.cpp`, `Scrollbar.cpp` | Labels, icons, numbers and errors change without a cut |
| 4 Collections | `MP8`, `MP9`, `MP10`, `MP12` | `Grid.cpp`, `LayoutTransition.*`, `PanelLayoutGlide.*` | Rows, tags and cards appear and grow |
| Close | `MP13` | Design system, docs, gallery | The rules are written and checked |
| Undecided | `MP14`, `MP15`, `MP16` | New API | Dialogs, busy buttons, toasts |

Wave 2 brings the most for its size. If only one wave is built, build `MP17`, `MP1` and wave 2. No application takes a DxUi
version with wave 2 or a later one before it has the setting of `MP17`.

## Rules for every item

An item is done when all of these hold. They are the rules of `W5.4`, `W5.5` and `W5.14`, not new ones.

- **State first**: value, focus, hit test, keys, layout, callbacks and UI Automation are final at the change. Only the
  picture moves. Nothing waits for a motion to end.
- **Reduced motion** (`MP17`): with the setting on, what moves is at its end in the first frame, and at most a fade in place
  runs, 140 ms or less. An item without that test is not done.
- **One motion per change**, on a token, retargeted from the value and speed shown. No duration in a control's source.
- **Frames**: no allocation once warm, no layout, no text shaping, no new Direct2D resource, no effect; the smallest
  region; no tick after the landing; nothing asked while unseen.
- **Lands at once** without a host, before the first paint, disabled or hidden, and under `Remove`. Under `Reduce` a fade
  in place plays and what moves lands. In High Contrast no colour is shown between two colours.
- **Lifetime**: a picture that outlives its content is a snapshot inside the 16 MiB budget
  (`PageTransitionAccess::RenderSnapshot`), takes no input and is in no UI Automation tree. Code that can run the
  application's code is followed by a lifetime check.
- **Tests**: a row in the control motion catalog (starts, landings, ticks, allocations, reduced motion, High Contrast) or
  a named test that proves the same clauses; the picture at rest is unchanged, pixel for pixel; every new test is seen
  failing first; `FX11`'s four refresh rates give the same path.
- **Both hosts**, LTR and RTL, 100 to 200 %, on the hardware adapter and on WARP.
- **Records**: a fragment under `Changes/`, the owning contract, the control's guideline, `docs/controls.md`, and a gallery
  strip at frozen progress.

## Wave 1: the setting and speed

- [ ] **MP17 Every application has a "Reduced motion" setting.** Required by the developer on 24 December 2026, who also set
  what it does: not to stop everything, but to reduce motion to a minimum that stays nice without the feeling of seeing it.
  - **Today, the library**: `ThemePalette::reducedMotion` turns reduction on and `reducedMotionForm` names its form. `Remove`,
    the default, lands every motion. `Reduce` is the one wanted here: part 2 built it in every control and tests it in every
    row of the motion catalog, but no application selects it. Both are fields of the palette, so an application must set
    them again each time it builds one, for each host. `MakeDefaultThemePalette` takes `reducedMotion` from Windows' "Show
    animations" setting.
  - **Today, the applications** (read in their `main` checkouts on 24 December 2026):

    | Application | Follows Windows | Its own setting | Missing |
    | --- | --- | --- | --- |
    | RedSalamander | Yes | Yes, in Preferences, General, but shown as "Animations": `System`, `On`, `Off` (saved as `ui.reducedMotion`, with the opposite sense) | The name. The plugin viewers (their theme record does not carry it), the credential prompt and the splash screen follow Windows alone |
    | RedMonitor | Yes | In its settings file only (`ui.reducedMotion`) | Something to click |
    | RedTilde | Yes | No | The setting |
    | RedXe | Its DxUi view never moves | `dock.animationMilliseconds`, for the dock's slide only | One setting for the slide and the raise of a widget |
    | RedPrism | **No**: both palettes write `reducedMotion = false` | No | The setting, and Windows' own, ignored today |

  - **What `On` looks like**:

    | Change | With reduced motion on |
    | --- | --- |
    | Hover, press, focus, selection | The same colour fade, on `spring.quick`: 90 % in 47 ms; at once for a key (`MP2`) |
    | A knob, a mark, a chevron, an indicator, a gliding row or tag, a scroll by the wheel | In its place at once |
    | A page or tab page | Both pages cross-fade in place, 140 ms, no slide |
    | A list, a menu, a tooltip (`MP3` to `MP5`) | Fades in where it stands, no travel |
    | A new text, icon or number (`MP6`) | Cross-fades in place |
    | A refused form (`MP7`) | No shake; the message fades in |
    | A new row, tag or child (`MP8`, `MP9`) | Fades in at its place; the others are already at theirs; a removed one is gone |
    | A card that grows, a slider that settles (`MP10`, `MP12`) | At its end at once |
    | A waiting indicator, a caret | At rest, as part 2 built it |

  - **Change, library**: a public `ReducedMotionPreference` (`System`, the default, `On` and `Off`) and
    `ApplyReducedMotionPreference(ThemePalette&, ReducedMotionPreference)`, called after a palette is built. `On` sets
    `reducedMotion` with the form `Reduce`. `System` gives that same look when Windows' setting asks for no animation, and
    full motion otherwise. `Off` plays full motion even when Windows asks for none, which RedSalamander already allows.
    `ThemeColors`, the record a plugin builds its palette from, carries it too. No process-wide switch: DxUi is linked into
    each module, so a plugin would not see it.
  - **Change, speed**: under `Reduce` the colour fades leave `spring.micro` (90 % in 93 ms, settled in 220) for `spring.quick`
    (47 and 110), the checked colours of `Toggle`, `Checkbox` and `RadioButton` too. The opacity fades stay on `curve.fade`
    (90 % in 65 ms). This waits for `MP1`'s token; the developer judges the result on the strips of `MP0`.
  - **Not changed**: the form `Remove` stays in the library, the default of an application that does not call the function
    and the form tests use. The setting does not offer it.
  - **Change, each application**, in its own repository: a visible setting named "Reduced motion" with these three choices,
    saved as `reducedMotion`, and applied at once without a restart to every window, dialog, menu, splash screen and plugin.
    What the application moves itself follows the same table: a window that slides or a tile that is raised is at its place
    at once, with a short fade where one is cheap. At `On` it also asks Windows not to zoom its windows
    (`DWMWA_TRANSITIONS_FORCEDISABLED`). Content that is itself a moving picture (a video, an animated widget of RedXe) is
    content and keeps playing.
  - **RedSalamander's label turns round**: its key and saved values already have the right sense and stay. What the user reads
    changes: the title, the description and the two choices, in its five languages, and the two places in
    `Preferences.General.cpp` that swap `On` and `Off` today. A user who had chosen animations `Off` finds reduced motion
    `On`, and sees short fades where nothing moved before; a test opens the page over each saved value.
  - **Gate, library**: at `On`, on both hosts, every row of the motion catalog and every surface of this plan shows no place,
    size or turn between its two ends in any frame, and lands by the first tick at or after 140 ms (a page cross-fade
    included); `On` chosen in mid-motion, with a list, a menu, a tooltip and a leaving picture on screen, puts what moves at
    its end in the next frame; the choice survives a theme, contrast and DPI change. In High Contrast a colour lands, as now.
  - **Gate, each application**: a test sets `On`, opens each of its windows and finds nothing drawn between two places
    and no motion frame once 140 ms have passed since the last change and its landing is drawn; the same at `System`
    with Windows' setting off.
  - **Order**: the library part comes first in this wave. An application can add its setting today on
    the field that exists, but until it takes a DxUi version with part 2, `On` lands every change with no fade: the form
    `Reduce` is not on `main` yet. RedPrism ignoring Windows' setting is a fault now, with or without this plan.
    **Size**: S for the library, S to M for each application.

- [ ] **MP0 Baseline and strips.**
  - **Why**: the comparison needs the same pictures and counts before and after, and none exist for the popups.
  - **Change**: before any other item, keep for each surface this plan touches a strip at progress 0, 0.25, 0.5, 0.75 and
    1, with full and with reduced motion (`DebugFreeze…` seams, hidden harness), and its counts: ticks, pixels
    repainted, allocations, bytes held. Add popup open and close to the scenes of `FX11` that take no focus (the
    `ComboBox` list; a menu needs `FX4`). Receipts go to `Z:\DxUi.Perf\evidence\MotionPolish_2026-12-24\`, not to git.
  - **Gate**: a second run on the same source gives the same counts and pixels. **Size**: S.

- [ ] **MP1 A speed for each direction.**
  - **Today**: a field moves on one token both ways. The press wash reaches 90 % after 93 ms, about three times the 30 ms
    of the reference. A check mark leaves on the token, and with the trace of overshoot, that drew it.
  - **Change**: add `spring.quick` (`MotionToken`, `tokens.json`, `ClassOf`; `PropertyMotion` gains it as its last value).
    The move helpers take an arriving and a leaving token. Hover in and press down use `spring.quick`; hover out and
    release stay on `spring.micro`. The `Checkbox` mark and dash and the `RadioButton` dot leave on `spring.micro`, named
    as movements so that `Reduce` still lands them. The `Checkbox` fill arrives on `spring.micro`, so it leads the mark by
    about 60 ms without a delay. The `TabControl`'s chrome moves on `spring.control`, so it no longer lands 78 ms (at 90 %)
    after the page it selects.
  - **Not changed**: the `Toggle`'s knob and the overshoot of `spring.control` (0.5 %; the reference has 4 %).
  - **Gate**: the catalog names both tokens for each row; a press released after one frame retargets without a jump; a
    pointer that crosses ten buttons in 100 ms leaves no more ticks than today. **Kill**: if the quick hover flickers
    when a pointer crosses a dense toolbar (judged on the strips), only the press uses it. **Size**: M.
  - **Needs**: `MP0`.

- [ ] **MP2 The keyboard lands at once.** Waits for `MPD1`.
  - **Today**: the highlight moved by a key fades in the `ComboBox` list, the menus, the `Grid` and the `Tree` as a
    pointer's does. A key repeats about every 33 ms and a fade settles after 220 ms, so four slots stay busy and earlier
    rows trail behind the current one. A focus ring fades in over the same time in ten controls, and so does the focus
    border of the `TextField`, the `ComboBox` and the `TagPicker`.
  - **Change**: a highlight, hover or selection change made by a key lands, together with any fade still in flight in that
    list. A pointer's change keeps its fade: in on `spring.quick`, out on `spring.micro`. The focus ring, tint
    and border are drawn and removed in the frame focus changes, as High Contrast already does. The rule goes in the
    shared slots (`SIM1`) and in `StateChangeLandsAtOnce`, with the cause of the change passed by the caller, not read
    from the last input.
  - **With it**: `D11` of part 2 (a row's text passes through a grey that is hard to read in mid-fade) stops for keys and
    halves for the pointer. If the strips still show it, the text changes colour in one step at the middle.
  - **Gate**: 30 arrow presses in one second light exactly one row in every frame; one landing and no tick per press; a
    `Tab` shows its ring in the first frame; pointer rows unchanged but for the token. **Size**: M.
  - **Needs**: `SIM1`, `MP1`.

## Wave 2: popups

- [ ] **MP3 The `ComboBox` list opens and closes.** Waits for `MPD2`.
  - **Today**: `OpenPopup` and `ClosePopup` change `_open` and `PaintOverlay` draws the whole list or nothing. The
    surface is in the view's own picture, so this needs no compositor.
  - **Change, open**: the list, its shadow and material as one picture, fades in on `curve.fade` and travels 8 DIP from
    the field's edge on `curve.page` (down when it opens below, up when above), on whole device pixels. No scale: the
    whole-pixel rule of `W5.13` covers translations only, so scaled text shimmers. The first frame is the one that shows
    the list today and is drawn at 25 % opacity or more, so the answer is seen in the same frame as now. Under a blurred
    material the pane stays in place and only its opacity moves; if that makes the blur again at each frame, the list
    lands there, as its highlight already does.
  - **Change, close**: the list is closed at once for everything but the eye; a snapshot taken at the close fades out on
    `spring.quick`, as the tooltip's leaving picture does. Choosing an item, Escape, a click outside and a lost focus fade;
    a scroll, a resize, a DPI or theme change, a hidden box and a box leaving its host land.
  - **Keep**: a list opened by typing (`MaybeAutoOpenPopup`) opens with motion once, not at each letter.
  - **Gate**: a click on an item in the opening's first frame selects it; Down then Enter 20 ms after the opening acts on
    the right item; the first frame comes no later than today; each frame repaints the popup's reach (about 77,600 pixels
    for a 212 by 248 DIP list at 100 %), never the view, after the opening and closing frames themselves; the callback that
    destroys the box during the close leaves no picture. **Kill**: if the snapshot costs more than 1 ms on WARP at the
    fixture's size, the close is a cut. **Size**: L.
  - **Needs**: `MP1`. Better after `F11` (a landing that repaints the whole view).

- [ ] **MP4 Menus open.** Waits for `MPD2`.
  - **Today**: a menu is a window of its own, shown whole. DWM draws its backdrop, border, corners and shadow, which the
    library's content cannot fade.
  - **First, a prototype** (S) of three ways, compared on captured frames: (a) the content alone fades and travels inside a
    frame that shows at once; (b) the popup's own DirectComposition visual moves (every menu popup already runs in
    `CompositionSwapChain` mode with one visual of its own, so this needs none of the layers of `W5.9`); (c) the alpha of
    the whole window. Choose the first that shows no empty pane for more than one frame at 60 Hz and no flash on a dark
    theme. If none does, stop here and hand the item to the compositor plan.
  - **Change**: the motion of `MP3`'s opening for the root menu, from the anchor's edge; a submenu travels 8 DIP from its
    parent row's side, mirrored in right-to-left. A second menu of the same `MenuBar`, or a submenu that replaces another
    in the same chain, is drawn at once.
  - **Not in it**: closing. The window is destroyed and the command sent at once; a fade needs a surface that outlives the
    popup, which is `W5.11`'s. A cut is a correct exit under rule 1.
  - **Gate**: the command of an item clicked in the first frame runs; the chain, hover cascade, capture and UI Automation
    events are those of today, in the same order; one frame rendered before the show, as now; the suites `Menu`,
    `MenuResources`, `MenuResourceScaling` and `MenuTextLayoutResources` pass, which **take real focus and run only when the
    developer agrees to the time**. **Size**: L.
  - **Needs**: `MP3` (its opening choreography).

- [ ] **MP5 The tooltip leaves quickly and moves on.**
  - **Today**: it hides over the same 140 ms it shows in. A pointer that moves to a neighbour hides it and waits the whole
    show delay again (500 ms by default).
  - **Change**: the hide fades on `spring.quick`. While a tooltip shows, or within one fifth of the show delay after it
    left, the next target's tooltip shows after that fifth instead of the whole delay (the reshow rule of Windows' own
    tooltips, to confirm in its documentation when built), and is drawn at full opacity: only the first one fades in.
  - **Not adopted**: the reference's glide between triggers. DxUi places the tooltip at the pointer, not on a trigger.
  - **Gate**: a pointer that crosses ten toolbar buttons in 300 ms shows no tooltip; one resting on each in turn waits the
    whole delay once; the deadline count and the inspection rules are unchanged; both hosts. **Size**: S.
  - **Needs**: `MP1`.

## Wave 3: content

- [ ] **MP6 Content that changes in place.** Waits for `MPD3`.
  - **Today**: `Label::SetText`, `Button::SetText`, `Button::SetLeadingIcon` and `StatusStrip::SetSectionText` replace the
    text between two frames.
  - **Change**: an opt-in `SetContentTransition(ContentTransition)` on those three controls, with `None` (the default),
    `Swap` and `Digits`. The control keeps the retained layout of the leaving text while it fades; layout, size and
    accessible name change at once.
    - `Swap`: the old content fades out and the new fades in on `curve.fade`, 4 DIP upwards for text; an icon stays in
      place. It covers the copy button (copy glyph, check, back): the application sets the glyph.
    - `Digits`: only the digits that changed cross-fade, matched from the right; the others are drawn once. When digit
      widths differ or more than 32 clusters changed, it is a `Swap`.
    - A change under a swap lands the first. A change less than one second after the last start lands at once, so a clock
      or a counter never moves without rest.
  - **Not adopted**: the reference's cross-blur. A live blur is an effect at each frame.
  - **Gate**: 0 allocations a frame after the first; one layout kept, released at the landing; a control with `None` is
    byte for byte as before and its size grows by at most one pointer; one name-changed event per change; ten changes in
    one second start one motion. **Size**: M.
  - **Needs**: `MP1`.

- [ ] **MP7 Validation is seen.**
  - **Today**: `FormField::SetValidation` shows or hides a small label in one frame and the form jumps by its height,
    unless the `FormPanel` glides.
  - **Change**: an explanation that appears fades in on `curve.fade`; one that changes swaps (`MP6`); one that goes is
    gone at once. Add `FormField::NotifyRejected()` for the moment the application refuses a submission: the editor
    moves 6, -6, 4 and 0 DIP on `spring.quick`, named as a movement, in one `MotionSequence` (four steps, its capacity;
    it has no user today), drawn beside the editor's own render effects, never written into them. `SetValidation` never
    shakes, since it may run at each keystroke.
  - **To look at first**: the explanation has no error colour, icon or border of its own (read in `DxUi.Forms.cpp`). Motion
    must not be the cue that carries the error: if that is confirmed, propose the look before the motion.
  - **Gate**: the editor's focus, caret, selection and composition are untouched during the nudge; a second refusal
    restarts it without a jump; under both reduced forms nothing moves; under `Remove` and in High Contrast the text is
    there at once.
    **Size**: S.
  - **Needs**: `MP6` for the swap.

- [ ] **MP11 The small parts that still snap.**
  - **Today**: the scroll bars of the `ScrollPanel`, the menus and the `RichTextEditor` change colour at once where the
    `Grid`'s and the `Tree`'s fade; the `RichTextEditor`'s frame snaps where the `TextField`'s moves; the `TextField`'s
    clear and reveal buttons snap; the `TagPicker`'s remove mark has no hover.
  - **Change**: the hot-strength fields of the `Grid` become one shared helper used by the others, and by the `ComboBox`
    list, whose bar changes colour only while it is dragged; the editor's frame reads the `TextField`'s two progresses;
    the two buttons take a hover and a press; the remove mark takes a hover.
  - **Gate**: a catalog row for each. A hover of a `RichTextEditor`'s bar or frame repaints that part alone, never the
    document. **Size**: M.
  - **Needs**: `MP1`.

## Wave 4: collections

- [ ] **MP8 Rows that appear and rows that load.**
  - **Today**: with `Grid::SetLayoutTransitionEnabled` the rows that stay glide, but a new row appears at once. A row
    that was loading replaces its placeholder in one frame, in the `Grid` and in the `Tree`.
  - **Change, new rows** (same setter): a row in view that the last paint's record does not hold fades in at its place on
    `curve.fade`, when at most 8 are new. More is a different list, as after a sort of a long model, and lands.
  - **Change, loaded rows** (both controls, no setter): a row whose placeholder was really drawn (after the 150 ms grace)
    draws its content from its first frame at 40 % opacity and fades to full on `curve.fade`. The data is never held back.
    A scroll lands it, and one arrival is one progress whatever its number of rows.
  - **Not in it**: a row that leaves. When the `Grid` learns of the change the model no longer has the row, and a picture
    of every row kept in case one leaves is not worth its bytes. The rows below close the gap.
  - **Gate**: no model read more than a whole paint makes; no allocation; a scroll through 100,000 pending rows starts no
    fade; UI Automation reads the final rows. **Kill**: if arrivals under a slow scroll add more than 10 % UI-thread time
    on `FX9`, loaded rows land. **Size**: M.
  - **Needs**: `SIM2`.

- [ ] **MP9 Tags of the `TagPicker`.**
  - **Today**: a tag added or removed appears or vanishes and the others jump, to another line at times.
  - **Change**: the tags use `LayoutTransitionRecorder` in its items form: a new tag arrives as an added child of `W5.5`
    does (it fades and grows from 0.92), the others glide on `spring.spatial`, a removed one fades out as a ghost first.
    The inner box keeps its place from the change on. On by default: the library draws the tags, as it does the `Tree`'s
    rows.
  - **Gate**: a second removal under the first starts from what is drawn; hit rectangles are final at the change;
    `SetSelectedValues` before the first paint moves nothing; a picker 20 tags long allocates nothing per frame.
    **Size**: M. **Needs**: `MP1`.

- [ ] **MP10 A child that grows.**
  - **Today**: in a gliding panel a child's place moves and its size changes at once, so a card that grows covers its
    neighbours while they travel.
  - **Change**: the glide block reveals the part that grew through a clip on the same spring, and a `CardPanel` draws its
    own frame at the revealed size. Its content is laid out once, at its final size. Shrinking is the same clip closing.
    Only in panels whose layout transition is on.
  - **Gate**: 0 layouts in a frame; the card and the one below it touch in every frame; the last frame is the resting
    picture. **Kill**: if a child that is not a `CardPanel` shows a cut edge on the strips, only `CardPanel` grows.
    **Size**: M. **Needs**: `SIM2`.

- [ ] **MP12 A `Slider` that settles on its ticks.**
  - **Today**: tick marks are drawn and mean nothing to a drag. The menus' slider item already moves between its stops.
  - **Change**: an opt-in `SetSnapToTickMarks(bool)`. During a drag the thumb follows the pointer and the value reported is
    the nearest tick; at the release the thumb goes to that tick on `spring.control`, held inside the track, and commits.
    Keys and UI Automation step from tick to tick. No ticks: no effect.
  - **Gate**: one commit per drag; a cancelled drag returns to its first value; off by default draws and reports what it
    does today. **Size**: S. **Needs**: `MP1`.

## Close

- [ ] **MP13 The rules, written and checked.**
  - **Change**: the [rules above](#rules-this-plan-adopts) in `Specs/DesignSystem/README.md` and the owning contracts; a
    table of what moves in each state of each control, next to the catalog so that the two are compared by a test; the gallery
    republished with the strips. The source scan exists (`Tools/MotionCore.psm1` of `W5.4` and `W5.14` refuses duration
    constants and transition fields outside the motion core, and reads of `reducedMotion` outside the policy): this item
    only shrinks its allow list and adds a case for a duration written as a bare number, if one gets past it.
  - **Gate**: the test fails on a control added without a row, and on a literal added to a control. **Size**: M.
  - **Needs**: every item that is built.

## Undecided: new surface

Not started before its decision. Each new control needs its catalog entry, factory, tests, tile, guideline and preview.

- [ ] **MP14 Dialogs, flyouts and sheets on `PopupLayer`** (`MPD4`). A `PopupLayer` draws its children or nothing, and an
  application that wants motion writes it itself and cannot animate a removal. **Shape**: a presentation given with the
  child: `Anchored(edge)`, `Centered`, or `Sheet(edge)`, with an optional dimmed background. Centred: fade and 8 DIP of
  travel. Sheet: its own extent on `spring.spatial`, a drag that follows the pointer and hands its speed to the release
  (`EvaluateDecay` and `Launch` exist for the scrollers). Dismissal is final at the call, with a leaving snapshot. Focus
  goes in and returns in the call, not at the end of the motion. **Size**: L.
- [ ] **MP15 A busy `Button`, and a progress ring** (`MPD5`). `Button::SetBusy(bool)`: the button keeps its width, refuses
  a second invocation, reports busy to UI Automation, and swaps its caption for the `Grid`'s spinner after 300 ms, kept at
  least 500 ms once shown, so quick work shows nothing. An optional result glyph swaps in before the caption returns
  (`MP6`). A ring is the same spinner as a control of its own. **Size**: M, and M for the ring.
- [ ] **MP16 Toasts** (`MPD6`). A host-owned stack in a corner: rise and fade in, three deep, paused while hovered or
  focused, announced to UI Automation, dismissed by key. A badge on a `Button` would come with it. **Size**: L.

## Not adopted

| Transitions | Reason |
| --- | --- |
| Confetti burst, Like button, Rating stars, Get Pro button, Gooey plus menu, Card stack hover, Avatar group hover, Learn more hover, 3D tilt, Image open tilt, Pro gradient text, Delete with smoky dissolve, Drag & drop with physics | Marketing or consumer effects. DxUi's applications are tools, and most need particles, 3D or a filter at each frame. |
| Shimmer text, Organic shimmer, Thinking states, Reasoning stream, Streaming text, Matrix dot loader, Image generation placeholder | Chat interfaces. A loop that repaints text for as long as work lasts also defeats the idle budget. Reopen for a consumer that streams text; the rich text editor would own it. |
| Number pop-in, Spinning counter, Texts reveal, Input clear with dissolve | Emphasis for its own sake; `Digits` and `Swap` cover the need. Text leaves a field at once because the user is about to type. |
| Dropdown menu morph, Icon morph, Spinner to check morph | A change of shape between two outlines; `MP6`'s swap and `MP15`'s result glyph say the same. |
| Floating label | `FormField` places labels above or beside, always readable. |
| Carousel, File dropzone, Date picker, Stepper progress, Sidebar collapse | Controls DxUi does not have. Each is a control plan, not a motion plan. |

Techniques refused everywhere: a cross-blur (an effect at each frame, against the frame rules); a scale on popups and
dialogs (their text shimmers between pixel sizes; the small growth of a child added to a gliding panel stays as `W5.5`
built it); a press scale on buttons, where DxUi already shifts the caption by 1 DIP;
the 4 % overshoot on controls.

## Licence

The [transitions.dev licence](https://github.com/Jakubantalik/transitions.dev/blob/main/LICENSE) lets anyone use the free
transitions in a product, forbids redistributing them as a competing motion kit, and ties their use inside UI kits that are
given away to a paid plan. DxUi is a public UI library, so it stays clear of the question: items are implemented from the
behaviour described here, in DxUi's own motion core. No CSS, script, text, picture or Pro recipe of theirs enters the
repository. The figures quoted above are for comparison.

## Risks

- **It reverses recent work.** `MP1` and `MP2` change rows that part 2 proved this month. They come first so that later
  items are proved once on the final speeds.
- **Everyone sees it.** `MP1`, `MP3`, `MP4`, `MP5`, `MP9` and the loaded rows of `MP8` change every consumer with no
  setter. That is why `MP17` comes first. Each fragment says so under what an application sees, and the consumers' own
  captures at rest must not change.
- **Tests that count ticks.** `W5.4` met several tests that assumed no motion after a change; `MP3` and `MP4` will meet
  more. Such a test takes a theme with motion removed, never a wait.
- **A busy UI thread still stalls all of this.** Only the compositor plan (`W5.9` to `W5.11`) cures it. If `MP4`'s way (b)
  works, tell that plan: a menu's opening could then be its first compositor animation.

## Proof and close

One proof round per wave: the suites it touched, in Debug, Release and under the sanitizer, on the merged tip. At the end:
the full validation, the three ARM64 builds, the consumer fixture, the catalog on both hosts, and the strips of `MP0`
beside the new ones for the developer to judge. An on-screen run is asked for each time.

The plan moves to `Specs/Plans/Done/` when all five applications have the setting of `MP17`, `MP0` to `MP13` are landed or
dropped by a decision recorded here, and `MP14` to `MP16` are decided or have a plan of their own.
