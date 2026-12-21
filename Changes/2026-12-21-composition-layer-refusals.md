- The library-internal compositor layers (W5.9, reached only from tests) no longer keep showing a card where its
  picture would be wrong. A `PageHost` transition now stays at its start, where the outgoing page shows the card as the
  layer does, until no layer is left under its pages (about three presented frames) instead of sliding and fading a
  page under a card still shown at rest; a card with a render effect of its own (scale, rotation, opacity, clip or
  render offset) is not promoted and a promoted one leaves; a layer paint refused for a popup material or a blurred
  backdrop pane is never published, the visual keeping the picture it showed until it goes; and a layer sent back by
  a page transition or an open Direct2D layer is not painted again under a picture it cannot show.
  - Validation: `TestCompositionLayerLeavesAPageInTransitionOnWarp`,
    `TestCompositionLayerRefusesTheOwnersRenderEffectsOnWarp`, `TestCompositionLayerMirrorsUnderTheDeviceScaleStateOnWarp`
    and `TestCompositionLayerDemotionShowsNoStalePictureOnWarp` judge every frame against the scene with layers off.
