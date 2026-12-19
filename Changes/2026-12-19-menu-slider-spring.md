- Menu slider items move on the control spring (W5.4): the thumb of a menu's slider item glides to a new stop on
  `spring.control`, like `Slider` and `ProgressBar`, instead of its own 160 ms ease-out.
  - What you see: the thumb reaches its stop after about 250 ms and comes to rest by about 450 ms, where it took 160 ms;
    between stops it passes its stop by a hair (about 0.5% of the distance) before it settles, and at the first and the
    last stop it stays inside the track. A
    drag across several stops keeps the thumb's speed instead of restarting it. The chosen value and its label change at
    once, as before, and reduced motion still places the thumb at once.
