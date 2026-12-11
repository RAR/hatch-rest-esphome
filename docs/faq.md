# Questions

**Which Hatches does it run on?**
The Rest+ (2nd gen, HBRESTPLUS2) and the Rest (2nd gen, HBREST2), on stock firmware 7.1.503 or newer. One image
serves both. The others: [other Hatch models](#other-hatch-models).

**Do I have to open it?**
No. It installs over Bluetooth and Wi-Fi from a computer: [Installing on a stock Hatch](install.md).

**Do I need Home Assistant?**
No. The Hatch has its own page and keeps its favorites and schedules itself. Home Assistant is there if you want
it.

**Do I need the Home Assistant card?**
No. In Home Assistant the Hatch is an ESPHome device: a light, a media player, switches, sensors and actions
(`favorite_play` starts a saved favorite by its number). The card puts the touch ring's and the schedules' editors
on a dashboard; the Hatch's own page has the same.

**Does it play from Music Assistant?**
Yes. A Sendspin player is built in: Music Assistant finds the Hatch by itself, and Spotify, AirPlay and web radio
play through it.

**Does the Hatch app still work with it?**
No. With this firmware on it the Hatch is out of Hatch's account and cloud.

**Can I go back to Hatch's firmware?**
Hatch's own recovery software stays on the Hatch, and Hatch's recovery reset starts it: it downloads Hatch's firmware
over Wi-Fi and installs it. Hatch's steps: [Rest](https://help.hatch.co/hc/en-us/articles/24146143040663-How-to-perform-a-recovery-reset),
[Rest+](https://help.hatch.co/hc/en-us/articles/24146136117015-How-to-Perform-a-Recovery-Reset). The reset is the
bottom (two-arrows) button held down while the Hatch powers up, so keep off that button at a start unless you mean
it. A [serial backup](serial-flashing.md) made before the install puts back exactly what was there; it means opening
the Hatch. Where this stands: [not done yet](#not-done-yet).

**Do the sounds stay?**
Yes. What is on the Hatch's card stays there and shows in the list.

**Do my favorites from Hatch's app come along?**
Yes, from 2026.12.50: Settings, Sound and buttons, Hatch app favorites, Read, then Add. Each favorite's colors,
sounds and volumes come over, up to three steps. Schedules are set up again on the Hatch's page.

**Does it need the internet?**
Only for updates and for music or radio from the web. Light, card sounds, schedules and the clock run without it.

**My Hatch is on old stock firmware.**
If the flasher shows a version older than 7.1.503, set the Hatch up once in Hatch's app, let it update, then
install.

**The clock is hours off.**
Settings, Timezone on its page shows the zone in use and where it came from: chosen there, Home Assistant's, the
set-up phone's, or built in (US Central). Choose yours there.

**What happens to the time over a restart?**
The Hatch keeps its own record of the time in memory that a restart leaves alone, because Hatch's stock bootloader
overwrites the checksum of the clock the chip itself keeps. It shows that time at once, but holds schedules for up to
40 seconds for internet time or Home Assistant to confirm it, and never lets it end what is on. After a power cut the
clock waits for a time source. [Details](web-page.md#the-clock-over-a-restart).

**How do updates arrive?**
From this repository. Tap Update on the Hatch's page, or switch on automatic updates and it installs at 2 AM. Updates
are signed: the Hatch installs only what this firmware's publisher signed. A version that does not prove itself is
replaced by the previous one.

**The page says "Open the Hatch by its own address".**
Open it by its IP address, `http://hatch-xxxxxx.local`, or the name your router gives it (`hatch-xxxxxx.lan`,
`.home`, `.internal`, `.localdomain`, `.home.arpa`).

**The page says "Press the Hatch's bottom button first".**
You are on the Hatch's own network. Press the two-arrows button twice (in travel mode: once) to allow changes for
5 minutes. [More](your-hatch.md#set-up).

**There is no Record button on the page.**
Browsers allow the microphone only on https pages, and the Hatch's page is plain http. Record from the Home
Assistant card, or send a voice memo from your phone's files.

**The battery no longer holds a charge.**
The Hatch works as long as it stays plugged in. The battery is one cylindrical 3.7 V lithium-ion cell on a three-wire
plug: [Your Hatch](your-hatch.md).

**Is the battery level exact?**
On battery it uses the original firmware's scale from the battery's voltage, in steps of 5. While charging it is an
estimate that rises with time and reads 100 only when charging has finished.

**Can I change the firmware?**
Yes. It is ESPHome: [Building and releasing](release.md).

**Something went wrong.**
[Open an issue](https://github.com/redi2001/hatch-rest-esphome/issues/new/choose) with the model and the stock
version the flasher showed.

## Not done yet

| | Where it stands |
|---|---|
| Going back to Hatch's app | Hatch's recovery reset puts Hatch's firmware back; setting the Hatch up in Hatch's app after it is not confirmed yet |
| Bluetooth speaker | a build of its own runs on a test Hatch; not paired with a phone yet, not in the release |
| An installer that needs no Python | not started |
| Shake gestures | switched off |
| Recording on the Hatch's own page | browsers need https for the microphone; the page is http |

## Other Hatch models

| Model | |
|---|---|
| Rest (1st gen) | No. It has Bluetooth only, no Wi-Fi |
| Rest+ (1st gen, HBRESTPLUS) | Not by the Bluetooth install: its stock firmware is another family (3.1.x). An [experimental build over serial](rest-plus-gen1.md) exists for its older module (ESP32-WROVER, 16 MB flash / 8 MB PSRAM per the FCC photo); it has not run on a unit, and the rest of its board is assumed to be the 2nd generation's |
| Restore 2, Restore 3 | Not supported. Their stock firmware takes an update the same way, but the board is another one, with two processors: it needs a firmware of its own |
| Rest Mini | Not supported. Its stock firmware (6.1.158) has no way in over Bluetooth |
| Another one | The flasher's **Find** step only reads: it names the model and its stock version. [Report what it shows](https://github.com/redi2001/hatch-rest-esphome/issues/new/choose) |
