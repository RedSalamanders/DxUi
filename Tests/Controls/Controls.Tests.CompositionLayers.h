#pragma once

// Compositor layers, slice 1 (performance and motion plan W5.9): a native host in composition presentation mode holds one
// DirectComposition layer for a PopupLayer child promoted by a test hook (src/Controls/DxUi.CompositionLayers.h). On WARP.

// Promotion makes exactly one layer of width * height * 4 bytes; the layer's record holds the child's picture and the main back
// buffer the picture without it; demotion puts the child back into the main surface.
void TestCompositionLayerPromotesAPopupChildOnWarp();
// A host in HwndSwapChain mode and an embedded host make no layers object, whatever the hook is asked.
void TestCompositionLayersNeverInHwndOrEmbeddedHosts();
// A resize, a DPI change, a simulated device loss, the unseen release and the detach leave no layers object and 0 live layers;
// after each (but the detach) the next frame paints the child in the main surface and a new promotion works.
void TestCompositionLayersReleasedOnEveryReleasePath();
// The oracle at 96, 120, 144, 168 and 192 DPI, the main surface lacking the card at each: the composed read with the layer
// equals the frame painted with layers off, exactly where the layer's alpha is 0 or 255 and within 1 per channel elsewhere
// (design kill criterion K1); a layer whose picture is wrong, and a right record composed one pixel off, are reported.
void TestCompositionLayerComposedReadEqualsLayersOffOnWarp();
// The image the system composes with the layer (the off-screen, non-activating presented-frame capture) equals the CPU composite
// within the same bound.
void TestCompositionLayerPresentedImageEqualsCompositeOnWarp();
// Measurements only (printed, not judged): the layer's BeginDraw to EndDraw and WaitForCommitCompletion for a 400 by 300 DIP
// layer and a full-window layer at 96 and 192 DPI, median and worst of 50, on WARP and on the default adapter; on a hardware
// default adapter, the process's local video memory before and after the promotion; and design 3.4's promotion whole, in each
// variant of its confirmation (a, the wait; c, 1 and 2 composed frames; b, none), with the presented frames from its commit to the
// frame that takes the subtree out. Runs only with DXUI_W59_LAYER_MEASUREMENTS=1 (review L5); otherwise prints and returns.
void TestCompositionLayerCostsAreMeasured();
// A layer never shows what the tree no longer shows: after the card's PopupLayer is hidden, the card is taken out and kept, the
// root is replaced while the old tree is kept, or the card moves wholly out of the view, the next frame leaves no layer and
// the composed read equals the frame painted with layers off.
void TestCompositionLayerFollowsTheTreeOnWarp();
// A layer is its owner's by lifetime, not by address: a promoted card destroyed and a new card made at its address before the
// next frame (bounded tries; "not exercised" when the allocator never reuses it) is painted in the main surface in that frame,
// and a promotion of it makes its layer.
void TestCompositionLayerMatchesItsOwnerByLifetimeOnWarp();
// The subtree's own paint into its layer demotes that layer through the test hook: nothing writes to the layer afterwards (proven
// under the address sanitizer), the layer goes and the card is back in the main surface.
void TestCompositionLayerDemotedInItsOwnPaintOnWarp();
// The promotion order of design 3.4: frame by frame through a promotion and a demotion, at each frame's present and after its
// commit, the main surface or a shown layer holds the card (never neither).
void TestCompositionLayerPromotionAndDemotionNeverLeaveAHoleOnWarp();
// Review M4: a forced failure of a promoted layer's paint (the bitmap over the surface, Direct2D's EndDraw, a device-loss result) commits no surface that is
// not wholly drawn, demotes the layer in that frame, leaves the host's paint context the main one, and the card is in the main surface by the next frame; a
// device loss reaches the host's loss handling and the layers' release commits nothing on it.
void TestCompositionLayerFailureLeavesNoUndrawnSurfaceOnWarp();
// Review M6 and L3: a paint of the PopupLayer on another context inside the host's frame (as a PageHost snapshot, shifted world)
// paints the card where it is asked and touches no layer; a capture-only frame neither paints nor commits a layer.
void TestCompositionLayerOnlyTheHostsOwnFrameDivertsOnWarp();
// Review M2: a promoted card holding a test control that draws only in the overlay pass: at 96, 120, 144, 168 and 192 DPI the
// main surface lacks that overlay and the composed read equals the frame with layers off within K1.
void TestCompositionLayerHoldsItsSubtreesOverlayOnWarp();
// Round 2a, review finding 4: a layer's removal is never committed in a frame whose main surface does not hold the card's whole
// extent: (A) a promoted card's label changes and the layer paint of that region frame fails; (B) the promoted card is moved out
// of its PopupLayer into a PageHost. By the screen model, every frame shows the card, and the layer ends with the card whole in
// the main surface.
void TestCompositionLayerRemovalWaitsForAWholeMainFrameOnWarp();
// Round 2a, review finding 6: a promoted card through a resize, a DPI change and a change of the shared generation: by the screen
// model every presented frame shows the card (no release commits the removal before the main surface holds it), and the layer
// ends with the card whole in the main surface.
void TestCompositionLayerReleasePathsKeepTheCardShownOnWarp();
// Round 2a, review finding 5: a promotion whose wait for its commit fails (forced) does not advance in that frame, and one whose
// compositor is not composing (forced) enters no wait and stays Promoting through the next frames; the main surface keeps the
// card whole meanwhile, and the promotion completes once the compositor composes. Round 2f: under the Wait rule, which the test
// selects (the product rule no longer waits).
void TestCompositionLayerPromotionWaitsOnlyForAComposingCompositorOnWarp();
// Round 2a, review finding 7: a promotion asked while the layer is demoting (before any frame of the demotion, and after its first)
// returns the layer to Promoting: it is painted again, committed and confirmed, ends promoted and is not removed.
void TestCompositionLayerPromotionDuringDemotionReturnsOnWarp();
// Round 2a, review finding 8: a promotion with nothing changing inside paints its layer once; a layer demoted before any commit
// showed it (in its subtree's first paint into it) goes at once, no commit showing its visual, the card whole in the main surface.
void TestCompositionLayerWastesNoWorkOnWarp();
// Round 2b, review finding 1: a promoted card whose page goes out in a PageHost transition, (A) drawn from its snapshot and (B)
// painted live, held at its start and then halfway: in every frame the card is shown once (never a hole, never a copy at
// another place or with other pixels), and the layer leaves through the protocol.
// The transition is asked halfway from its first frame: no frame from SetPage on shows the card both in its layer and in the
// page (the progress stays at its start until the layer is gone), and once it is gone the transition is drawn where asked.
void TestCompositionLayerLeavesAPageInTransitionOnWarp();
// A promoted card that takes a render effect of its own (scale, rotation, opacity, clip, render offset) leaves through the
// protocol, and a card with such an effect is not promoted. Each frame the layer leaves in is composed twice, with its visual
// repainted under the effect (the mirror) and with the picture it showed before: the mirror, the smaller error, differs nowhere
// outside the layer and at no more than 1 opaque layer pixel, by at most 8 levels (the scale's, beyond K1), and at fewer than the kept picture.
void TestCompositionLayerRefusesTheOwnersRenderEffectsOnWarp();
// At 120 and 144 DPI a promoted card whose ancestor then takes a pure translation (W5.13's device-scale state) leaves, every
// frame judged against the scene with layers off (the layer's repaint under that state).
void TestCompositionLayerMirrorsUnderTheDeviceScaleStateOnWarp();
// Round 2b, review finding 3: at 120, 144 and 168 DPI the card's PopupLayer under an ancestor translated by 4 DIPs (W5.13's
// device-scale state): every frame shows the card once, the composed read is within K1 of the main surface alone at rest and
// after a region frame inside the card's left part, and no layer holds the card (Describe names the device-scale state).
void TestCompositionLayerUnderTheDeviceScaleStateOnWarp();
// Round 2c, point 1: a card whose surface blurs the view behind it (Acrylic popup material, W5.12), (A) promoted, (B) asked into
// a layer without its pane which then appears: no frame shows the layer's Solid fill over the blur (the composed read stays within
// K1 of the main surface alone), no layer holds the card at rest, and Describe names the pane in (A), the popup material in (B)
// (round 2d: a popup material surface is refused, pane or not).
void TestCompositionLayerRefusesABackdropPaneOnWarp();
// Round 2c, point 2: the card's PopupLayer under an ancestor scaled by 1.25, and one rotated by 10 degrees, at 96 and 144 DPI:
// every frame from the promotion on shows the card once and the composed read at rest is within K1 of the main surface alone; both
// are refused, Describe naming the ancestor's transform (round 2d: the scale too).
void TestCompositionLayerRefusesAnAncestorScaleOrRotationOnWarp();
// Round 2g, point 1: the commit that shows a promotion's visual fails. (1) E_FAIL: every frame shows the card once (the failed
// commit showing nothing), the layer never becomes promoted with no commit having shown it, the card is in the main surface
// afterwards and a later promotion works. (2) A device-loss code: the host's loss handling runs once (one whole frame of a
// recovered chain), the layers commit nothing after it, their release commits nothing, and the card is in the main surface.
void TestCompositionLayerFailedCommitConfirmsNothingOnWarp();
// Round 2g, point 2: the card's PopupLayer under (a) a ScrollPanel whose viewport cuts the card, (b) one whose viewport holds it,
// (c) one scrolled until its viewport cuts the promoted card, (d) an ancestor whose rectangular render-effect clip cuts it: in every
// frame the composed read equals the main surface alone outside the ancestors' clip and shows the card once. Prints whether the
// main surface alone shows the card outside that clip (a PopupLayer's children paint in the overlay pass).
void TestCompositionLayerUnderAnAncestorClipOnWarp();
// Round 2d, point 1: a card painting itself with the Solid popup material (its shadow over content, no backdrop pane), asked into
// a layer near the right and bottom edges of a 480x320 view, in a 240x160 view, away from the edges, and at 144 DPI: every frame
// shows the card once, no layer holds it at rest (Describe names the popup material) and the composed read is the main surface's.
void TestCompositionLayerRefusesAPopupMaterialCardOnWarp();
// Round 2d, point 3: a promoted card's ancestor scaled from 1.0 to 1.25 over ten frames, then back, at 96 and 144 DPI: the scale's
// first frame refuses the layer (Describe names the ancestor's transform), which leaves through the protocol; every frame shows
// the card once, the demoting frames included (round 2e: the demoting layer is painted with the scaled card, its record within 1
// level of the card painted now), and at rest at both ends the composed read is within K1 of the main surface alone; the layer's
// size and its bytes held and at their peak are printed per frame.
void TestCompositionLayerUnderAnAnimatedAncestorScaleOnWarp();
// Round 2d, point 1: a popup material surface painted under an ancestor translated by whole DIPs has the pixels of the same
// surface painted in place within 2 levels (the blur's rounding), its shadow included, at its first paint and from what it kept,
// at 96 and 144 DPI.
void TestPopupMaterialShadowFollowsATranslatedWorldOnWarp();
// Round 2d, point 2: two composition windows share one DirectComposition device; window A changes its promoted card's layer
// ((ii) a new size whose paint fails, (i) a new place in a frame that does not present), then window B commits a change of its
// own layer: nothing of A's visual tree that A has not committed is on the device then, and A's card is shown once before, after
// and in A's following frames.
void TestCompositionLayerAnotherWindowsCommitPublishesNoPendingTreeOnWarp();
// Round 2c, point 4: a promoted card with a label, far from the view's origin, after a whole frame; a region frame elsewhere that
// meets where the card and its string lie in the layer's surface paints only its own rectangle and releases no retained string.
void TestCompositionLayerPaintLeavesNoNotesInTheMainSurfaceOnWarp();
// Round 2c, point 5: while a promotion waits for its confirmation, a change of a swatch's size inside the card through layout
// alone shows in the layer from the next frame (the composed read judged frame by frame). Round 2f: the promotion is held waiting
// under the Wait rule with the compositor taken as idle (the default rule never holds it).
void TestCompositionLayerQuietFrameShowsALayoutChangeOnWarp();
// Round 2f, point 1: a promotion under the default rule never waits for the compositor (its wait is 0 microseconds) and takes the
// card out of the main surface at the next presented frame, the card shown once in every frame.
void TestCompositionLayerPromotionLeavesAtTheNextFrameWithoutWaitingOnWarp();
// A promoted card demoted until its visual's removal is committed: the layers object is freed (the host's Divert back to its one
// null test), Describe keeps its figures, a frame without layers makes none, and a new promotion makes it again and is shown.
void TestCompositionLayerFreesTheIdleLayersObjectOnWarp();
// The bytes the layers report count every surface alive: at a repaint at a new size the new surface and the one shown until the
// commit (the peak holds both), and at a demotion the removed visual's surface until its removal is committed.
void TestCompositionLayerCountsEverySurfaceAliveOnWarp();
// Round 2e, point 1: a promoted card (no text) whose layer leaves through the protocol because its subtree changes: an ancestor's
// scale starts (96 and 144 DPI), its content changes in the frame its demotion is asked, a popup material or a backdrop pane
// appears in it. In every frame from the change until the visual is gone, the layer shows the subtree as it paints now (its
// record within 1 level of the subtree painted on another target, never the picture it last committed) and nothing outside the
// layer differs from the main surface alone; the differences against the main surface alone are printed per frame.
void TestCompositionLayerDemotionShowsNoStalePictureOnWarp();
// Round 2e, point 2 (evidence only, DXUI_W59_LAYER_MEASUREMENTS=1): on WARP and on the default adapter, for each rule that confirms
// a promotion's commit, N promotions of a card (DXUI_W59_CONFIRM_SAMPLES, 1000 by default), the screen read after every frame at once
// and after one compositor frame (PrintWindow): the reads that showed the card nowhere, the time the UI thread was blocked per
// promotion and the presented frames to the take-out; then N demotions with the visual taken out a presented frame later (today)
// and in the commit right after the present that put the card back.
void TestCompositionLayerPromotionConfirmationIsMeasured();
// Round 2f, point 2 (evidence only, DXUI_W59_LAYER_MEASUREMENTS=1; nothing judged): with the measurement switch that keeps a popup
// material surface on its layer, a card painting the menu popup's Solid material and an open ComboBox list, each at 96, 120, 144 and
// 168 DPI, light and dark, held still and 0.5 DIP off, on WARP and on the default adapter: the composed read against the main surface
// alone, the partly covered pixels and how many differ by 1, by 2 and by 3 levels or more, by zone (shadow, corners, rim, body).
void TestCompositionLayerPopupMaterialOnALayerIsMeasured();
