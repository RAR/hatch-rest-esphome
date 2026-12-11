# Hatch Rest and Rest+ (2nd gen) on ESPHome

Open firmware for the Hatch Rest+ (HBRESTPLUS2) and Rest (HBREST2), both 2nd generation. The first-generation Rest
and Hatch's other products are different hardware and are not covered. (For the first-generation Rest+, HBRESTPLUS,
there is an [experimental build over serial](docs/rest-plus-gen1.md), not yet run on a unit.) No account, no cloud:
the Hatch runs on your Wi-Fi with a page of its own and, if you want it, Home Assistant. One firmware serves both
models, and it installs over Bluetooth without opening the unit.

<img src="docs/images/demo.gif" width="300" alt="The Hatch's own page: set-up, the touch ring, schedules, sounds and settings">

## What it does

- Light, sounds from its card, touch ring, schedules, child lock and clock, all kept and run on the Hatch.
- Wake-up alarms with snooze, sunrise colors, and light effects: Rainbow, Candle, Ocean, Aurora, Sunset, Breathing,
  Twinkle, and one that moves with the sound.
- Your own recordings: MP3, WAV, a voice memo or any audio, sent from its page or the Home Assistant card.
- [A web page of its own](docs/web-page.md) for set-up and control.
- Time zone chosen on the page, or taken from Home Assistant or the phone it was set up from.
- Signed updates, on request or nightly. A version that does not prove itself is replaced by the previous one.
- Home Assistant if you want it. A Sendspin player is built in: Music Assistant finds the Hatch by itself and
  plays Spotify, AirPlay or web radio through it.

## Start here

| You want to | Go to |
|---|---|
| Put it on a stock Hatch | [Installing on a stock Hatch](docs/install.md) |
| Use a Hatch that runs it | [Your Hatch](docs/your-hatch.md) |
| Ask something first | [Questions](docs/faq.md) |
| Build or publish the firmware | [Building and releasing](docs/release.md), [esphome/README.md](esphome/README.md) |

## Home Assistant

The Hatch shows up as an ESPHome device. The [Hatch card](https://github.com/redi2001/hatch-rest-card) puts every
Hatch in the house on one dashboard; it reads and saves the touch ring and schedules on the Hatch.

[![Add the Hatch to Home Assistant](https://my.home-assistant.io/badges/config_flow_start.svg)](https://my.home-assistant.io/redirect/config_flow_start/?domain=esphome)
[![Add the Hatch card](https://my.home-assistant.io/badges/marketplace_repository.svg)](https://my.home-assistant.io/redirect/marketplace_repository/?owner=redi2001&repository=hatch-rest-card&category=plugin)

<img src="docs/images/card.png" width="300" alt="The Hatch card in Home Assistant">

Blueprints for your own automations on the buttons:

| Blueprint | |
|---|---|
| Rest+ buttons: tap, hold, double and triple press on all seven | [![Import](https://my.home-assistant.io/badges/blueprint_import.svg)](https://my.home-assistant.io/redirect/blueprint_import/?blueprint_url=https%3A%2F%2Fgithub.com%2Fredi2001%2Fhatch-rest-esphome%2Fblob%2Fhome%2Fblueprints%2Fautomation%2Fhatch-rest-plus-2%2Fbuttons.yaml) |
| Touch ring favorites, for [the original Rest firmware](docs/original-rest-firmware.md#touch-ring-blueprint) | [![Import](https://my.home-assistant.io/badges/blueprint_import.svg)](https://my.home-assistant.io/redirect/blueprint_import/?blueprint_url=https%3A%2F%2Fgithub.com%2Fredi2001%2Fhatch-rest-esphome%2Fblob%2Fhome%2Fblueprints%2Fautomation%2Fhatch-rest%2Ftouch-ring-favorites.yaml) |

## Rest and Rest+

The same firmware; it reads which board it is on when it starts.

| | Rest+ | Rest |
|---|---|---|
| Battery and charging base | yes ([power controller](docs/rest-plus-power.md)) | none |
| Battery level and power source on its page | yes | none |
| Start over (wipe its settings) | hold power and the two-arrows button about 6 s | hold the two-arrows button 10 s |
| [Travel mode](docs/your-hatch.md#travel-mode) | hold the two-arrows button 3 to 6 s and let go | none |
| Status lights underneath | Wi-Fi, battery, lock | Wi-Fi, lock |

[`esphome/hatch-rest.yaml`](docs/original-rest-firmware.md), the original project's Home Assistant firmware for the
Rest, is here too. **Never put that one on a Rest+.**

## Reference

| | |
|---|---|
| The firmware | [the Hatch's own page](docs/web-page.md), [config guide](docs/rest-plus-2-esphome.md), [what differs from stock](docs/fork-changes.md) |
| Hardware | [in brief](docs/hardware-in-brief.md), [full map](docs/hardware-map.md), [teardown](docs/teardown.md), [clock display](docs/display-protocol.md), [Rest+ power](docs/rest-plus-power.md), [Rest+ indicators](docs/rest-plus-indicators.md) |
| Stock firmware | [architecture](docs/firmware-architecture.md), [how it was analysed](docs/methodology.md), [open questions](docs/open-questions.md), [fetching an image](fetcher/README.md) |
| By hand | [probe firmware](docs/probe-firmware.md), [serial flashing](docs/serial-flashing.md), [host tests](tests/README.md), [analysis helpers](tools/README.md), [contributing](CONTRIBUTING.md) |

## Credits

A fork that stands on two people's work:

- **[w1ll1am23/hatch-riot-re](https://github.com/w1ll1am23/hatch-riot-re)**: reverse engineered the stock firmware
  and the hardware, and wrote the ESPHome firmware for the Rest.
- **[martinemde/hatch-riot-re](https://github.com/martinemde/hatch-riot-re)**: ported it to the Rest+ and wrote the
  Bluetooth flasher that installs without opening the unit.

This repository adds the on-device favorites and schedules, the Hatch's own page, signed self-update with its
safety nets, and one image for both models ([details](docs/fork-changes.md)).

## Licence

[GPL-3.0](LICENSE), the licence of the ESPHome device code this firmware is built on. Copyright the authors:
w1ll1am23, martinemde and redi2001, each for their part.
