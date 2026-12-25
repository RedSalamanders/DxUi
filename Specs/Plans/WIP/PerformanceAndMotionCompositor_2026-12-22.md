# Performance and motion plan, compositor: layers, independent scrolling and animations, 22 December 2026

Status: HOLD — created on 22 December 2026, when the developer decided to move the compositor section out of the
[performance and motion plan, part 2](../Done/PerformanceAndMotionPart2_2026-12-13.md), so that part 2 closes on its sections A
and C ("Yes, split B"). This plan holds that section whole, as it stood that day, with two points of other items that
need it. A ticked item is implemented; an unticked item is not. Nothing of it is in progress: it waits for part 2 to
close, and resumes when the developer says.

- **Owning contracts**: [performance and resources](../../Core/Core_PerformanceAndResources.md),
  [architecture](../../Core/Core_Architecture.md), [controls and layout](../../UI/UI_ControlsAndLayout.md),
  [input and accessibility](../../UI/UI_InputAndAccessibility.md),
  [embedded rendering](../../Rendering/Rendering_EmbeddedD3D11.md),
  [Win32 host](../../Rendering/Rendering_Win32Host.md) and [validation](../../Testing/Testing_Validation.md).
- **Coordinated plans**: [part 2](../Done/PerformanceAndMotionPart2_2026-12-13.md) holds the rest of the performance and motion
  work. Its judged scroll run (`W0.10`) chooses whether the scroll layer (slice 7 of `W5.9`) is built, and its `W5.6`
  and its tab drag picture each hand one point over (last section). [Remaining work](RemainingWork_2026-11-04.md) owns
  D-P1 and D-Q1, as before.
- **Item numbers**: every item keeps the number it has in part 1 and in part 2 (`W5.9`, `W9.8`, `W5.10`, `W5.11`),
  because code comments and tests name them.
- **Where the code is**: the mechanism of slice 1 is on `main` since part 1. The corrections of its third review are on
  the part 2 branch and reach `main` with it; the commits this plan names are on that branch.
- **Budgets, assumptions and fixtures**: `G6`, `G7`, `A3`, `A5`, `A13`, `A16`, `FX5`, `FX9`, `FX11` and `FX12` are
  those of [part 1](../Done/PerformanceAndMotion_2026-11-13.md) and keep their definitions there.
- **Measurements**: this plan has no receipt yet. Where its receipts go is open: the repository keeps reviewed receipts
  under `Measurements`, and for part 2 the developer took them out of git on 22 December 2026.

## Decisions that bind this plan

The developer's decisions, in the developer's words where they have a name; each binds the items named.

- **"Twice the window"**: the layers' cap is twice the bytes of the window's surface; blur surfaces are counted
  beside (`W5.9`, `W9.8`).
- **"Yes, allow 1 level"**: a partly covered layer pixel may differ by 1 level, an opaque or transparent one by none
  (`W5.9`, tab drag picture).
- **"Not now, internal"**: no public API for layers (`W5.9`, `W9.8`).
- **"Next frame"** (13 December 2026): the promotion rule of layers (`W5.9`).
- **Refused states** stay in the main surface (`W5.9`).
- **Popup material on a layer**: NOT decided; until it is, popups stay out of layers (`W5.9`).
- **Measurement**: memory and CPU are measured on the hardware adapter and on WARP (every item).
- **On-screen runs**: an on-screen judged run is never started without the developer's agreement, asked before each run
  (`W5.9`'s M5; `G6` in `W5.10`).
- **Default presentation mode**: still the developer's to decide (`A5` of part 1; `W5.9`–`W5.11`).
- **"Yes, split B"** (22 December 2026): the compositor has this plan of its own.

## Order of work

`W5.9` first: the open points of its slice 1 (M5 at screen level, the mirror under an open paint layer, the opaque
pixel of a scaled layer's leaving frame, a build without diagnostics), then its slices 2 to 6 in order. Slice 7 is
built only if the rule of part 2's `W0.10` chooses (c). `W9.8` needs `W5.9`, whose slice 4 carries the cap; `W5.10`
needs slice 7; `W5.11` needs `W5.9` and `W5.6`. Two items that edit the same source file do not run at the same time.

## Items

- [ ] **W5.9 Compositor layers (rest).**
  - **Part 1**: the mechanism only (`src/Controls/DxUi.CompositionLayers.*`), reachable from tests, used by NO
    control; the promotion rule "Next frame"; six refusals (page transition, device scale, open paint layer, ancestor
    transform, backdrop pane, popup material).
  - **Why**: every slide, fade or scroll repaints the window on the UI thread, so a busy UI thread stalls motion (`G7`
    today: every frame).
  - **Change**: first the open points of the third independent review of slice 1, whose verdict is "not yet safe to
    build slice 2 on, though it is close":
    - [x] M1: clips pushed by ancestors. Not a defect: a layer's owner is a `PopupLayer` child, painted in the overlay
      pass, where neither a `ScrollPanel` viewport nor a clip effect clips; the main surface shows the card outside
      those clips too, and a test compares every frame (0 pixels beyond 1 level). Left open: a clip an application's
      own `PaintOverlay` pushes around a `PopupLayer` is unknown to the library.
    - [x] M2: a commit that fails confirms nothing: every layer leaves (one never shown at once, a shown one through
      the protocol), a device loss goes to the host's loss handling at the next frame, another failure is retried at
      most 8 frames in a row.
    - [x] M3: at the start of a page transition the card is shown twice, in different places, for about three
      presented frames. Corrected (below): the transition is held at its start until the layer is gone.
    - [x] M4: the owner's own render effects are not refused. Corrected (below): refused.
    - [ ] M5: the next-frame rule relies on an order of commit and
      present (`CommitLayers` (`src/Controls/DxUi.CompositionLayers.cpp:390`)) that DirectComposition does not
      document; verify it at screen level.
    - [x] L1: a committed layer that meets a backdrop pane or popup material publishes the Solid fill above the blur.
      Corrected (below): the refused paint is never published.
    - [x] L2: a `W5.5` layout glide is ignored (suspected). Read by the worker: it cannot happen today (below).
    - [x] L3: layer bytes are miscounted. Corrected (below).
    - [x] L4: the layers object outlives its last layer. Corrected (below).
    - [x] L5: test switches are compiled into the product. Marked as diagnostics (below).
    - [x] L6: some tests test only test-only code or can pass on wrong code. Tightened (below).
    - [x] M3, M4, L1 and L2, by a worker on 21 December 2026, on this branch the same day (`b88a86c46`), each
      with a test that fails on the base (logs kept by the worker, read by the conductor):
      - M3: while a layer is left under a `PageHost`'s pages its transition is held at its start, where its
        picture is the one the layer shows; the time held is taken off the transition's clock, so it then
        runs its whole length. A layer sent back by a page transition is not painted again. Before: 1 frame
        showed the card twice with the outgoing page from its picture and 1 with it painted live; after: 0
        and 0. The review's "about three presented frames" was 1 stepped frame in the test. The cost, by
        reading and not measured per present: the transition starts about 2 presented frames later when a
        layer is under its pages. A hook in `PageHost::Tick`; nothing for a `PageHost` with no layer.
      - M4: a control with a render transform, an opacity below 1 or a clip of its own is refused, and a
        promoted one leaves (a new refusal reason, `OwnerEffects`). Before: the layer stayed for each of
        scale, rotation, opacity, clip and render offset, and the composed picture at rest was beyond the
        bound for scale and rotation. After: refused, and the picture at rest is within the bound.
      - L1: a refused material paint is never published; the visual keeps the picture it showed until it
        goes. Before: 2 frames published it in each of the two cases; after: 0. The existing test asked for
        "shows the subtree now" in these two cases; it now asks for the unchanged picture there.
      - L2: a layer's owner is a child of a `PopupLayer`, which has no layout transition; a gliding ancestor
        of the `PopupLayer` is read as any ancestor's translation. Nothing changed but a comment.
      - The mirror under the device-scale state, which the review suspected: a new test passes on the base
        (0 bad frames at 120 and 144 DPI). Kept as it is.
      - [x] In the one frame where a layer leaves after its owner took a scale, the test printed "1 opaque
        pixel, largest 49 levels". Read again by the second worker (below): the 49 was the largest
        difference of ANY pixel, at a partly transparent one; the opaque pixel is 7 levels off.
      - [ ] Open: a layer under an open Direct2D layer is no longer mirrored either, with no test: the
        worker found no way for a committed layer to meet one today. To keep or to take out.
      - The worker ran the four tests and the whole suite `WindowHost` in Debug: pass. The conductor's quick
        checks pass on the commit.
      - [x] Done in the proof round of 22 December 2026 on `b8b32e3aa` (the part 2 branch, no worker building):
        `WindowHost` whole in Debug, in Release and under the sanitizer, its 37 layer tests among them there, with no
        sanitizer report.
    - M5 waits for a run at screen level, which needs the developer's agreement.
    - [x] L3, L4, L5 and the rest of L6, by a second worker on 21 December 2026, on this branch the same day
      (`00eca927a`), on the conductor's choices: the wait at a promotion and its test stay until M5 is settled
      (the wait is the way back from the next-frame rule); the count of layer bytes made only grows by its
      definition (work done), so only the bytes held are corrected; L5 is a marking, since diagnostics are
      compiled into every build. The conductor read the change and the logs:
      - L4: the layers object is freed at the end of a frame that leaves no layer, removal, commit or device
        loss waiting; a promotion makes it again. Before: the test fails ("the layers object outlives its
        last layer"); after: freed after 3 commits. Its diagnostics stay readable for the host, and are
        forgotten when the host releases its layers (its end included).
      - L3: the bytes held count every surface alive: each layer's newest, the one its visual still shows
        until the commit that shows the newest, and those of visuals taken out until their removal is
        committed. Before: a peak of 105,600 bytes at a repaint with two surfaces alive (81,664 and
        105,600), and 0 held while a removal waits; after: 187,264 and 105,600. Test records and staging
        textures are not counted. After a failed commit the figure may stay too high until the next one
        that succeeds; never too low.
      - The scaled layer's leaving frame, the same in Debug, Release and under the sanitizer: with the
        mirror, 1 opaque pixel 7 levels off for a scale and 0 for rotation, opacity, clip and render offset;
        with the picture kept instead, 448 to 522 opaque pixels off. No pixel outside the layer differs.
        The mirror is kept; the test now bounds it (at most 1 opaque pixel, at most 8 levels).
      - [ ] Open: for a scale, that 1 opaque pixel 7 levels off is beyond the design's bound for opaque
        pixels, in the one leaving frame. Its cause is not proven (the worker infers edge coverage rounded
        at the layer's shifted origin).
      - L6: the next-frame test must now judge at least 2 frames with the layer; the removal test asserts
        that no page transition runs. Neither addition was seen failing on the base: they only tighten.
      - L5: the test switches, their setters, the test record, the forced failures and the wait are under
        `DXUI_ENABLE_DIAGNOSTICS`. [ ] A build without diagnostics was not tried (no configuration has it).
      - The worker's runs: the whole suite `WindowHost` in Debug (pass) and in Release (the first run failed
        in a keyboard test this item does not touch, see "Checks owed across items" in part 2; the second passed, 37
        layer tests), 10 layer tests under the sanitizer (pass). The conductor's quick checks pass.
      - [x] The conductor's own build and runs: the same round of 22 December 2026 (above).

    Then the slices of the design, in order, each in composition mode only, adding no thread, timer or swap chain:
    - [ ] Slice 2: offset, opacity and clip; commit-only frames at the paced compositor time; promotion and demotion.
    - [ ] Slice 3: regions, the cover rule and a layer verifier.
    - [ ] Slice 4: automatic popup promotion, the cap and its reporting, the cap's text in the performance contract.
    - [ ] Slice 5: `PageHost` transitions.
    - [ ] Slice 6: hardening (unseen release, resize, DPI change, retarget and detach) and hardware receipts.
    - [ ] Slice 7, last, only if `W0.10`'s rule chooses (c): the scroll layer.
      - The judged run of 23 December 2026 (part 2's `W0.10`) met no clause of the rule: no way gives 0 missed frames
        in every run, (c) included (3, 1, 0, 1, 0 of about 1,192 refreshes). Decided by the conductor on the night of
        23 December 2026, while the developer was away, to confirm (`D8` of `MotionTestGapsFollowUp_2026-12-23.md`):
        the scroll layer is not added on that receipt. `W5.10` names this slice among its needs: whether independent
        scrolling justifies the layer on other grounds is decided when this plan runs.
        The developer answered `D8` on 24 December 2026 ("Build it later"): the scroll rectangle is built under its own
        plan, [ScrollRectangle_2026-12-24.md](ScrollRectangle_2026-12-24.md); that answer adds no scroll layer.

    Popup material on a layer is NOT decided. Measured on 13 December 2026 on 64 cases: no case within 1 level, 123 to
    3,383 pixels 2 levels off per case, up to 6 pixels 3 or more, largest 6 levels, 12 to 89 opaque pixels differing
    in the dark theme. Until the developer decides, popups stay out of layers. The design's other questions (popup
    linger, whole-pixel offsets, connected transitions, drag ghosts, tooltip over a layer, the layer memory fixture,
    the header member) are not recorded as decided (to confirm).
  - **Assumes**: `A5`, `A3`: native composition mode only; embedded hosts get no layers.
  - **Gate**: layered output equals a full repaint on WARP within "Yes, allow 1 level"; hit testing and UI Automation
    bounds match under layer offset; device loss rebuilds layers with 0 live objects leaked at teardown; layer memory
    reported; the cap is "Twice the window". **Kill** (part 1): if layer memory for `FX5` exceeds 32 MiB, `W5.10` stays
    opt-in per scroller (to confirm how this figure reads under "Twice the window"). **Kill** (design): K1, a
    difference at a fully opaque or transparent layer pixel or of more than 1 level anywhere stops the item; K2, a
    presented frame with the subtree missing keeps layers test-only until fixed; K3, a promotion costing more than
    one frame at 60 Hz promotes one frame ahead of motion or drops popup promotion; K4, commit-only frames that
    cannot be paced without a new timer or thread leave moves repainted and the gain moves to `W5.11`.
  - **Needs**: `W0.9` (part 1); `W0.10` for slice 7 only. **Size**: L.

- [ ] **W9.8 Retained-scene and layer caps.**
  - **Moved whole from part 1.** After the `W4.0` no-go no retained operation, tile or atlas exists (`W4.3` closed
    unbuilt), so what this item caps is layers (`W5.9`), in-window blur and popup backdrops.
  - **Why**: one 4K layer or blur scratch is 33,177,600 B. The 64 MiB embedded cap bounds one surface with a 128 MiB
    replacement peak; it is not a per-view budget, and `WindowHost` has no cap.
  - **Change**: add to [performance and resources](../../Core/Core_PerformanceAndResources.md), beside the surface
    cap, the layer cap "Twice the window" (twice the bytes of the window's surface), with blur surfaces counted beside;
    layer bytes are internal ("Not now, internal"), read through counters and test accessors. Trim at preparation
    start only. The part 1 text named 32 MiB on ComplexUi and a 16 MiB tile cap from `A16` (to confirm what remains
    of them).
  - **Gate**: `FX5`, `FX9`, `FX12` at 4K: layer bytes within the cap; embedded replacement peak ≤ 128 MiB; 0 trims
    outside preparation start.
  - **Needs**: `W5.9`, `W9.1`. **Size**: M.

- [ ] **W5.10 Independent scrolling.**
  - **Moved whole from part 1.**
  - **Why**: scrolling, fling and overscroll run on the UI thread (`W5.7`), so they hitch whenever it is busy.
  - **Change**: DirectManipulation viewports for `ScrollPanel`, `Grid`, `Tree` and `RichTextEditor` drive the scroll
    layer's offset on the compositor: pan, inertia, rails and overscroll continue while the UI thread is busy. The UI
    thread receives viewport updates and paints content ahead of the scroll into the virtual surface. Keyboard, wheel
    and UI Automation scrolling go through the same viewport. Composition mode only; elsewhere the `W5.7` fling.
  - **Assumes**: `A5`, `A13`.
  - **Gate**: `FX9` fling with the UI thread blocked for 500 ms: presented offset keeps advancing (`W0.8` trace); `G7`
    0 UI-thread frames after the first while panning; `G6` on hardware; touch pan without mouse promotion; UIA
    ScrollPattern and keyboard parity tests. **Kill**: without UIA and keyboard parity the scroller stays opt-in.
  - **Needs**: `W5.8`, `W5.9` (its scroll layer, slice 7), `W5.7`. **Size**: L.

- [ ] **W5.11 Compositor animations.**
  - **Moved whole from part 1.**
  - **Why**: every animated frame is a UI-thread tick and repaint; DirectComposition runs animations of visual
    properties in the composition engine from cubic segments
    ([animation](https://learn.microsoft.com/en-us/windows/win32/directcomp/animation)).
  - **Change**: for a property on a layer (offset, opacity), the `MotionValue` is sampled once into cubic segments that
    match position and velocity at each knot, refined until the error is below 0.25 device px (offset) or 1/255
    (opacity), and handed to `IDCompositionAnimation`: `PageHost` slide and fade, popup open and close, connected
    transitions (`W5.6` snapshots as layer content), indeterminate progress (repeat). The UI thread draws the first
    frame; a retarget resamples from the analytic value and velocity at the retarget time. The embedded host publishes
    layer-and-curve descriptions (texture region, property, segments, start time) that the application may animate;
    if it does not, the control falls back to the `W3.5` animation request.
  - **Gate**: `G7` on `FX11` in composition mode: 0 UI-thread frames between the first frame and settle; segment error
    within the bound against the closed form at 240 Hz sampling; retarget keeps `|Δx'| = 0`; reduced motion creates 0
    animation objects; embedded: descriptions published and the fallback ticks only while unconsumed.
  - **Needs**: `W5.1`, `W5.6`, `W5.9`, `W3.5`. **Size**: M.

## Points handed over from part 2

Each depends on an item of this plan and left part 2 with it on 22 December 2026.

- [ ] From `W5.6` (connected transitions): the bytes of a `PageHost`'s snapshots count against the `W9.8` cap when it
  exists (today a 16 MiB budget per `PageHost`).
- [ ] From the tab drag picture (`TabControl`): its slice 4, the lifted tab's picture in a compositor layer. It needs
  that item's slice 3 (the picture in the main surface), which stays in part 2. Gate, from that item: the layer path
  equals the main surface path within "Yes, allow 1 level". Kill, from that item: if the layer path cannot meet the
  equality bound or shows a double shadow, the slice is dropped and the picture stays in the main surface.
- [ ] From `W5.4` (the `ComboBox` list's row highlight), handed over on 23 December 2026: frames of the size of the two
  rows that change (about 11,500 pixels against 77,559). They need the popup's shadow and backdrop extents not to
  depend on the clip inside the pane, or the popup on a surface of its own (`W5.9`); that would also lift the limit
  under Mica and Acrylic, where the highlight lands at once today.
- Not an item, a reading to keep, from part 2's `W5.4` (a popup's open and close with motion, not built): a fade of the
  popup's content alone is possible without the compositor; a fade of the window itself needs `W5.9`; a close must not
  wait (the window is destroyed and the command sent at once), so a closing fade needs a surface that outlives the
  popup. `W5.11` names "popup open and close" among its animations.
