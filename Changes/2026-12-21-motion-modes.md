- Reduced motion has a form an application can select: `ThemePalette::reducedMotionForm`, a `MotionMode` and the last
  field of the structure, for use while `ThemePalette::reducedMotion` is on. `Remove`, the default, lands every motion at
  once, as before. `Reduce` is for keeping color and opacity fades, turning a page change into a cross-fade and landing
  every other movement. `Full` means `Remove`.
  - `MotionPolicy` gains the same form (`reducedForm`), `Mode()` and `Allows(MotionClass)` for the classes `Fade`,
    `Spatial` and `Loop`; `ShouldAnimate()` is true only when every motion plays. `MotionPolicy{true}` and
    `MotionPolicy{false}` mean what they did. `DXUI_HAS_MOTION_MODES` announces the addition.
  - Validation: the `Animation` suite checks the mode and the allowed classes for every setting, the class of each motion
    token, and that values, colors and sequences given a `Reduce` policy play fades and land the rest without asking for
    a frame. What the controls show under `Reduce` is checked with the change that makes them follow it.
