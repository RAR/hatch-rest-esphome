# The Hatch's own web page

A Hatch on this firmware serves a page at `http://<its address>/`: light, sound, touch ring, schedules and
settings. No Home Assistant, account or app. Everything set up on the page is kept on the Hatch and run by it.

The release image includes it. In another config it is one package:

```yaml
packages:
  hatch: !include hatch-plus-example.yaml
  web: !include hatch-plus-web.yaml
```

A 1st generation Rest+ (no card) has it in [hatch-gen1.yaml](../esphome/hatch-gen1.yaml): there the config names the
Hatch's own sounds (`hatch_web.sounds`: name, address, the page's group) and gives no `source_id`, and the page offers
those sounds and nothing of a card's (sound files, recordings and uploads, the Hatch app's favourites, the place in a
track). `GET /api/about` then says `"card": false` and lists them in `sounds`.

The connection is plain HTTP: keep the page on a trusted home network. The page answers only when opened by the
Hatch's IP address, its name, `<name>.local`, or a name a home router gives it (`<name>.lan`, `.home`, `.internal`,
`.localdomain`, `.home.arpa`); any other name gets "Open the Hatch by its own address".

## What the page does

| Tab | Contents |
|---|---|
| **Home** | the touch ring: add, change, reorder and remove its items |
| **Schedule** | wake-ups and bedtimes: time, days, what plays, how long. Each can be switched off |
| **Play** | any sound on the card (with search), My recordings, volume, pause, track position; the light's color, brightness and effect; the clock's brightness |
| **Settings** | device name, timezone, 12- or 24-hour clock, clock visibility, Child Lock, the night-light button's light, travel mode, firmware, Wi-Fi and power |

The top row of every screen says what is on now (tap it for the light and sound), with a timer (15 to 120 minutes)
and a power button that turns everything off while something is on. On a Rest+ it shows the battery level, green
while the Hatch has power; Settings, About says how long a full charge is away while it charges (an estimate).

**My recordings.** A group in the sound list. An MP3 or WAV goes up as it is (up to 50 MB). Anything else the
browser can play, a phone's voice memo or a video's sound included, is converted in the browser to a 16 kHz mono WAV
first (up to 20 minutes). Recordings go onto the card under `/Recordings`, play like any other sound, and can be
renamed and deleted. The Home Assistant card takes the same files (up to 5 minutes, 10 MB) and sends them in pieces
over Home Assistant's own connection to the Hatch, so the Hatch need not reach Home Assistant. A **Record** button
appears where the browser allows the microphone, which needs an https page: in the card, not on the Hatch's own
http page.

Clock visibility and Child Lock can follow local time windows or light and sound activity. A window that crosses
midnight uses the day it starts.

Touch-ring items and schedules:

- Up to three steps each. A step has its own light, sound, volume, clock brightness, light fade and top-tap action.
- A step advances after a timer or after one play of the sound. The last step can stay on until stopped. **Next
  step** skips ahead.
- A routine can enable Child Lock while it runs.
- A schedule can start over other playback, or skip if the Hatch is busy.
- A schedule's slow light can use **Sunrise colors**: from deep red through amber to its own color.
- A schedule marked as a wake-up alarm has a snooze length in minutes (0 for none). While it sounds, a tap on the
  top snoozes it and a hold ends it; the page has a Snooze button too. The Wake-up alarms switch pauses schedules
  marked as alarms.
- After a restart or a power cut an eligible routine comes back at its step and card playback position, and ends
  at its own end time.
- Spotify and AirPlay come through Music Assistant: the Hatch is a Sendspin player, which it finds by itself.

## Set-up and sign-in

The release image ([`esphome/hatch-release.yaml`](../esphome/hatch-release.yaml)) has nobody's Wi-Fi in it. Steps
for its people: [Your Hatch](your-hatch.md). Build and updates: [release.md](release.md).

1. **Set-up Wi-Fi.** With no network saved, the Hatch opens an open network named after itself (`hatch-a1b2c3`).
   Joining it opens the page (captive portal); `http://192.168.4.1/` works too.
2. **One screen.** Pick a network and save: the Hatch restarts onto it, taking the phone's time and, when the
   phone's timezone is on the page's list, its timezone. A network it cannot join in about a minute is forgotten
   and the set-up Wi-Fi reopens.
3. **Its address.** `http://<name>.local/`. Settings has a button that scrolls the address across the clock.
4. **Sign-in.** None by default. A password set in Settings makes the page use HTTP digest sign-in as `hatch`.
5. **Starting over.** Settings, Start over; or hold power and the two-arrows button about 6 seconds (Rest+), or the
   two-arrows button 10 seconds (Rest). Everything saved is erased and set-up begins again.

### Timezone

The schedules and the clock run on the Hatch's local time. The timezone is the first of these that is known
(`hatch_web/zone_book.h`):

| | From | Kept |
|---|---|---|
| 1 | Settings, Clock, Timezone: one chosen from the list | until "Automatic" is chosen there |
| 2 | Home Assistant, which reports its own timezone with the time (Home Assistant 2026.3 or newer) | on the Hatch, through restarts and while Home Assistant is away; replaced when Home Assistant reports another |
| 3 | the phone or computer the Hatch was set up from, when its timezone is on the list | on the Hatch |
| 4 | the firmware (`timezone:` in the configuration; US Central in the release image) | |

- Settings shows the timezone in use and, under it, where it came from: "Chosen here", "From Home Assistant", "From
  the phone it was set up with" or "Built in".
- "Automatic" in the list takes a choice off again.
- Any timezone Home Assistant has works. It arrives as a rule without a name; the page shows the list's name for the
  rule, or the rule itself as POSIX TZ text (`<+0545>-5:45`).
- Home Assistant shows the same as the diagnostic entity **Time Zone**, and can set it with the page's requests
  `zone` and `zone_auto` through `hatch_request`.
- When the timezone changes, what is on carries on and ends when it would have. Schedules in the hours the clock went
  over are started late within their usual bounds or reported as missed. A schedule that already started that date
  does not start again.

### The clock over a restart

The Hatch writes the wall clock and the chip's slow-oscillator count to a time anchor in memory that a restart keeps
and a power cut does not (`hatch_plus/time_anchor.h`); ESP-IDF's own retained clock is not usable, because Hatch's
stock bootloader overwrites its checksum. At the next start the time is the anchor's plus the oscillator's count
since. That time is "kept", not "set": the clock and Recent use it at once; the minute ticks wait up to 40 s for a
time source (internet time once it has really synchronised, Home Assistant, or the page), then go through the
minutes the restart covered, each schedule once; and a kept time never ends or stretches what is on until a source
confirms it. An anchor is not used after more than 5 minutes, or after 20 restarts in a row with no time source in
between; after a power cut the clock waits for a time source.

### Over the Hatch's own network

The Hatch's own network has no password. A Hatch that has a home Wi-Fi opens it when it cannot find that Wi-Fi,
and in travel mode. There (`hatch_web/access.h`):

| | |
|---|---|
| Reading | always |
| Changes | after a press: the bottom button twice (in travel mode once). Open for 5 minutes from the last request, 30 minutes from the press at most. Otherwise "Press the Hatch's bottom button first" |
| Never | firmware check, install, automatic updates and update address; start over; the page password; sending a recording ("Only from the home Wi-Fi") |

A Hatch with no home Wi-Fi yet is set up there with nothing held back but the firmware requests.

For a house build with a fixed password, set `hatch_web.password` to a unique 16-63 character secret.

## With Home Assistant

The page works the same with Home Assistant connected, the touch ring and schedules included; the timezone is Home
Assistant's unless one is chosen on the page ([Timezone](#timezone)).

The touch ring and the schedules are kept on the Hatch only. The page and Home Assistant change the same lists, and
each sees the other's changes (`rev` in the items). Home Assistant works them with the page's own requests
through actions (`hatch-plus-web.yaml`; each gives a reply, so they are called with `return_response`):

| Action | Takes | Gives |
|---|---|---|
| `esphome.<name>_hatch_request` | `body`: one request of `POST /api/do` as JSON text, for example `{"op":"ring_save","name":"Bedtime","step":{...}}` (`ring_save`, `ring_delete`, `ring_move`, `sched_save`, `sched_on`, `sched_skip`, `sched_delete`, ...) | `status` (200 when done) and `body`, the page's own answer as text |
| `esphome.<name>_hatch_items` | `offset` | `GET /api/items` in pieces of at most 3000 bytes: `data`, `next` (the offset to ask for next, -1 after the last), `total`, `rev` (changes when the lists do) |
| `esphome.<name>_hatch_stock` | `offset` | the favorites Hatch's own app left on the card (`GET /api/stock`, a binary file) in pieces of at most 2100 bytes: `data` in base64, `next`, `total`; `status` 404 where the Hatch has none |

A save stores values: nothing is lit or played. The answers are the page's, byte for byte.

**Next Schedule** and **Turns Off** are timestamps for dashboards and automations (when the next schedule starts,
when what is on ends), and two buttons start or skip the next schedule:
[entities](rest-plus-2-esphome.md#more-entities-and-actions).

Two sensors say what the Hatch is doing with them:

- **Schedule Decision**: one line for every schedule whose minute comes and for what becomes of a run,
  `<count> <entry> <date> <time> <decision>` (`12 3 2026-03-08 06:30 started`). Decisions: `started`, `early`
  (started ahead of its time on request), `already` (its minute came after an early start), `skipped`, `alarms_off`,
  `waiting` (it waits while something plays), `empty`, `missed`, `second` (another schedule of that minute started),
  `failed`; then `snoozed`, `back`, `ended` (its own end) or `stopped` (by hand, or by something else starting).
  The last line is published again after a restart.
- **Routine Step**: the step of the routine that is on (0 for the first), -1 when there is none.

## Known limits

- **Sign-in is HTTP digest over plain http.** ESPHome's digest code does not track the number it hands out and does
  not cover the request's body, so a request read off the network can be sent again with another body.
- **A Wi-Fi entered on the set-up page replaces the ones built in** (`save_wifi_sta` -> `set_sta`: ESPHome uses
  only the saved network). A new build of a config with networks built in drops the saved one (it is kept under
  the build's config hash): update such a unit near a network its new build knows.
- **A request that changes something must call its body `application/json`** at the start of the content type.

## If it ever keeps the Hatch from starting

- When the Hatch has not stayed up for a minute three starts in a row, the next start leaves the page off
  (`boot_guard.h`; the log says so). The Hatch can then take another firmware over the air. Unplugging and
  replugging gives the page a fresh chance. Nets for a bad firmware: [release.md](release.md).
- ESPHome's unprotected firmware upload address (`/update`) is limited to an active ESPHome captive portal. The
  release image uses the Hatch's own set-up page and updates through ESPHome's authenticated native OTA.

## Travel mode (Rest+)

Wi-Fi off and the set-up network closed, for a Hatch away from home; buttons, touch ring, child lock, clock and
the schedules on the Hatch go on. Steps for its people: [your-hatch.md](your-hatch.md#travel-mode).

| | |
|---|---|
| On / off | two-arrows button held 3 to 6 s and let go (ignored if the power button was pressed during the hold: that is starting over; ignored if it began in the first 3 minutes after a start: that hold is the original firmware's pairing gesture, used to install this one); Settings, Travel mode (`{"op":"travel","on":true}`); Home Assistant's **Travel Mode** switch |
| Clock | `trvL` when it goes on and for 2 s at each start in travel mode; `hoME` when it goes off; `PAGE` and the address when the page's network opens |
| Voice | "Travel mode on", "Travel mode off" (not when it ends by itself) |
| Radio | stopped (ESPHome `wifi.disable`); a Hatch that starts in travel mode never starts it |
| The page while away | one short press of the two-arrows button opens the Hatch's own network alone, for 5 minutes from the last request, with changes allowed; `/api/state` has `"travel":{"on":true,"page_s":<seconds left>}` and the page shows a Travel mode line with Off |
| Leaving | always with a restart; the light and sound that were on come back with it |
| Ends by itself | on external power only: a look for the home network's name 10 s after power arrives and every 2 minutes (about a second each). It counts once the Hatch has missed home 3 looks in a row, so one switched on at home stays in travel mode |
| Kept | on / off and "has been away", through restarts and power cuts; start over clears it; saving a Wi-Fi on the page ends it |
| Wi-Fi light | yellow |
| Firmware on trial | waits ([release.md](release.md)) |
| Automatic update | skipped |

The decisions are in `hatch_web/travel.h` (host test `tests/host/hatch_web/travel_test.cpp`); `hatch_web.cpp` does
what it decides.

## How it is built

| File | Role |
|---|---|
| `esphome/components/hatch_web/web_limits.h` | how long and of what a page password, a Wi-Fi name and password, a name and an update address may be, and what is said when they are not. The page is told them in `GET /api/about` (`limits`, with the largest recording and the kinds taken from `sd_cache/recordings.h`) and keeps no copy |
| `esphome/components/hatch_web/access.h` | who may ask for what: the Host check, the sign-in, the Hatch's own network and the button's window |
| `esphome/components/hatch_web/web_api.h`, `api*.cpp`, `api_types.h`, `api_json.h` | requests and answers over a `Device` interface (`api.cpp`: which request is answered by what and who may make it; `api_state.cpp`: what the page reads; `api_ops_*.cpp`: the changes, by subject): `GET /api/about` (name, firmware, limits; the update password never to the page, only to Home Assistant through `{"op":"about"}`; a Hatch without Home Assistant updates through its own Update button), `GET /api/state`, `GET /api/items`, `GET /api/library?dir=&offset=`, `GET /api/recent`, `POST /api/do {"op": ...}`, `POST /api/upload?name=` (a recording, written to the card as it arrives) |
| `esphome/components/hatch_web/hatch_web.{h,cpp}`, `hatch_web_*.cpp`, `hatch_web_kept.h` | the `Device` on the hardware and the link to ESPHome's web server (`hatch_web.cpp`: start and main loop; `_http`: the web server's task; `_device`: the `Device`; `_setup`: the Hatch's own Wi-Fi and the first set-up; `_travel`: travel mode; `hatch_web_kept.h`: what is kept through restarts). Requests are answered in the main loop. While ESPHome's Wi-Fi set-up page is up, this page stands aside |
| `esphome/components/hatch_plus/ring_model.h` | the touch ring and schedules as editable lists; `HatchPlus::replace_stores()` puts both back at once. Ring items in slots 0 and up, schedules from slot 9 down |
| `esphome/components/hatch_web/page/` (the frame `page.html`, `page.css`, and the script in parts, joined in the order `build_page.py` lists), `catalog.json` (names for the card's files, the palette) | `build_page.py` packs them into `page_gz.h` (about 42 kB gzipped). Run it after changing any of them; a test fails when `page_gz.h` lags |

## Testing without a Hatch

```sh
python3 tests/hatch_web_sim.py 8765      # the page, the real request code and a pretend Hatch: http://127.0.0.1:8765/
pytest tests/test_hatch_web.py tests/test_hatch_plus_ring_model.py
PW_FROM=<dir with node_modules/playwright-core> CHROMIUM=<chrome binary> node tests/browser/hatch_web_page.mjs
```

The simulator and `test_hatch_web.py` need the JSON library's headers, which a firmware build leaves in its build
folder (build any config once, or fetch them as [tests/README.md](../tests/README.md) says).

Not covered: the link to ESPHome's web server, memory with a page open, and the Wi-Fi set-up page answering while
this component is installed.
