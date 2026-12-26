- The library-internal compositor layers (W5.9, reached only from tests) free their state at the end of a frame that
  leaves no layer, removal or commit waiting, so a host whose last layer is gone pays one null test per panel child
  again instead of a search of its layers; the layer bytes the diagnostics report now count every surface alive (the
  surface a visual shows until the commit that replaces it, and a removed visual's surface until its removal is
  committed), so the reported bytes and their peak can be higher than before.
  - Validation: `TestCompositionLayerFreesTheIdleLayersObjectOnWarp` and
    `TestCompositionLayerCountsEverySurfaceAliveOnWarp`; `TestCompositionLayerRefusesTheOwnersRenderEffectsOnWarp` now
    bounds the frames a card with a new effect leaves in.
