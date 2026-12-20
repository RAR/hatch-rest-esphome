"""hatch_noise: sounds made on the Hatch itself (white, pink and brown noise, and an ocean swell), for a Hatch with no
card of sounds (the 1st generation Rest+'s own, in its flash chip, are played by hatch_stock_sounds). A media source:

  media_source:
    - platform: hatch_noise
      id: noise_source

plays hatch-noise://white, hatch-noise://pink, hatch-noise://brown and hatch-noise://ocean, without end, until stopped.
See noise_math.h for how each is made."""
