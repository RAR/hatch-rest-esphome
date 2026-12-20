"""hatch_stock_sounds: the 1st generation Rest+'s own sounds, played from the W25Q128 flash chip on its HSPI bus, where
the original firmware keeps them (see stock_sounds.h for the layout and the format). A media source:

  media_source:
    - platform: hatch_stock_sounds
      id: stock_source

plays hatch-stock://N, the original's track N, in a loop until stopped. The chip is only ever read."""
