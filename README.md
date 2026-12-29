# cat-medicine-dashboard

A wall-mounted touchscreen that tracks a cat's medication, so the question
"did she already get it today?" has an answer you can see from across the
room.

![Home screen](docs/home.png)

Kim needs medicine three times a week. A note on the fridge kept getting
lost and two people kept not knowing whether the other had done it. This
is a Raspberry Pi and a touch panel that answers that, and shows a photo
of her while it waits.

LVGL 8.3, hand-written C, no UI builder. Runs as a systemd service,
straight to the framebuffer - no X, no Wayland, no browser.

## Screens

| Calendar | Settings |
|---|---|
| ![Calendar](docs/calendar.png) | ![Settings](docs/settings.png) |

![Lights](docs/lights.png)

The look is GB Engineering's: **Light** follows the website's config tool,
**Dark** the Dual Pro remote. Switch in Settings.

![Dark theme](docs/dark.png)

- **Today** - the photo, the time and date, the temperature and weather, a
  countdown to the next trip, and three buttons: Lights, Games and Log. *Log*
  records vomiting, food or medicine; logging medicine twice on one day takes
  it back. Medicine is mentioned under the date only on a scheduled day.
- **Calendar** - a month grid, green dot for a dose and red for vomiting,
  with month/streak/vomiting stats and a recent list. Food is logged and
  listed but deliberately not marked on the grid: it happens most days and
  would colour in every cell.
- **Lights** - one row per Philips Hue room. Tap anywhere on the row to
  toggle it, drag the slider to dim, and **hold** a row with tunable-white
  bulbs to pick between three whites - Relax 3200K, Daylight 4500K and
  Energize 5500K, each swatch painted the colour it sets. Three presets
  rather than a slider: a 347-step range is a lot of choice for something
  people want in about three states. There is no on/off switch on purpose,
  the row itself is the target - far easier to hit standing at a wall
  panel. It follows the bridge, so a lamp switched from a phone or a wall
  switch shows up here within a second, and a room whose bulbs have
  dropped off the Zigbee mesh says *unreachable* and disables its controls
  instead of accepting taps that do nothing.
  A button along the bottom arms the **daylight automation** (below) and
  says what it is actually doing, not just whether it is switched on.
- **Games** - Snake, Tetris and Pong for one or two Bluetooth controllers.
  See [Games](#games).
- **Settings** - backlight, night dim, which weekdays are medicine days,
  auto brightness, a reminder toggle, and buttons to export or reset the
  log.

Navigation is a left icon rail, hidden by default. Tap the grip on the
left edge to bring it in; tap the rail anywhere that is not an icon to put
it away. It also hides after 30 seconds, or as soon as you pick a screen.

Every screen except Today returns to Today after 30 seconds untouched, so
whoever next walks past the panel finds the dose status on it rather than
whatever was left open.

It snows on 24 and 25 December. The buttons turn 3D, and snow settles on them
and on the panels until a touch, or its own weight, brings it down.
`src/snow_phys.h` has the physics and `make test` checks it.

On weekday mornings the countdown makes way for the **next departures** from the
local bus stop. After the trip the slot shows the week.


## Hardware

- Raspberry Pi 3A+ (anything with a DSI connector and 512MB will do)
- [Waveshare 9" DSI touch panel (B)](https://www.waveshare.com/9-dsi-touch-b.htm),
  720x1280 - mounted landscape, so the UI is 1280x720 and LVGL rotates in
  software
- A **good** power supply. See [Power](#power) - this is not optional.

## Setup

Raspberry Pi OS Bookworm or later, with the panel already working under
`/dev/fb0`. No desktop environment needed.

**1. Clone and build.** LVGL is not vendored (125MB), so `setup.sh`
fetches it:

```sh
git clone https://github.com/georgebenett/cat-medicine-dashboard.git ~/cat-medicine-dashboard
cd ~/cat-medicine-dashboard
./scripts/setup.sh          # clones LVGL release/v8.3, builds. A few minutes on a 3A+.
```

**2. Add photos.** Any PNG in `photos/`, one shown per day. They must
cover the 490x666 window exactly - see [Photos](#photos) for why the size
matters and how to convert phone pictures:

```sh
mkdir -p photos
# ...copy PNGs in...
```

**3. Install the services.** `deploy.sh` installs every unit, enables them
at boot and restarts the dashboard:

```sh
./scripts/deploy.sh
```

> The unit files hardcode `/home/georges/cat-medicine-dashboard`. Edit the five
> `cat-*.service` / `lvglapp.service` files if your user or path differs.

That is enough for the dashboard itself. The rest is optional.

**4. Weather** (optional, no API key). Set your location in
`cat_cfg.txt`; it defaults to Malmö:

```
lat=55.6078
lon=12.9982
```

**5. Departures** (optional, southern Sweden). Needs a free
[Trafiklab](https://www.trafiklab.se/) ResRobot v2.1 key - Skånetrafiken
shut their own API down in 2021:

```sh
echo 'transit_key=YOUR_KEY' >> cat_cfg.txt
./scripts/transit.py --lookup "Malmo Varnhem"        # find the stop ids
./scripts/transit.py --lookup "Lund Scheeleparken"
```

then add `transit_from=` and `transit_to=` with those ids.

**6. Lights** (optional). Needs a Philips Hue Bridge on the same network.
No cloud account and no internet: the bridge's own CLIP v2 API is local.
Google's Home APIs ship as Android and iOS SDKs only, so a headless Pi
cannot use them anyway - and routing a switch through two clouds to reach
a bridge in the next room would be worse if it could.

```sh
echo 'hue_bridge=192.168.1.20' >> cat_cfg.txt   # curl https://discovery.meethue.com
./scripts/hue.py --pair                                 # press the round button first
echo 'hue_key=THE_KEY_IT_PRINTS' >> cat_cfg.txt
./scripts/hue.py --once                                 # should list your rooms
```

Rooms come from the bridge, so they are named and grouped wherever you
already set them up in the Hue app. Any Zigbee bulb paired to the bridge
works, Philips-branded or not.

**Vacuum** (optional, Roborock). The Cleaning screen: a button per room and
Clean all, each opening mode (vacuum, mop, both), passes and suction.

```sh
sudo apt install libopenjp2-7
python3 -m venv ~/roborock-venv
~/roborock-venv/bin/pip install 'python-roborock[cli]==7.38.0'
~/roborock-venv/bin/roborock login --email YOU          # emails you a code
~/roborock-venv/bin/roborock list-devices
~/roborock-venv/bin/roborock home --device_id ID        # room segment ids
```

then `roborock_rooms=Kitchen:17,Bedroom:20,...` in `cat_cfg.txt` (up to 8).

**7. Off-device backup** (recommended). `cat_log.csv` is the only
irreplaceable thing here and it lives on an SD card. `backup.sh` copies it
into a clone of a private repo and pushes hourly:

```sh
git clone git@github.com:YOU/cat-log-backup.git ~/cat_backup
./scripts/backup.sh                                  # check it works
```

It commits only when the log actually changed, and a wifi drop is not an
error: the commit is on disk and the next run pushes it. `$CAT_BACKUP_REPO`
overrides the clone location. To restore an older state - say a bad
shutdown truncated the file:

```sh
cd ~/cat_backup && git log --oneline         # every backup is a commit
git checkout <commit> -- cat_log.csv
cp cat_log.csv ~/cat-medicine-dashboard/ && sudo systemctl restart lvglapp
```

## Configuration

`cat_cfg.txt` sits next to the binary. Everything in it is also settable
from the Settings screen except where noted:

```
days=42                medicine-day bitmask, bit0=Sunday. Default Mon/Wed/Fri
name=Kim
backlight=50           remembered brightness, restored at startup
bl_auto=0              panel brightness follows the hallway lamp
quiet_from=23          night dim starts (hour)
quiet_to=6             night dim ends (hour)
dim_pct=15             night brightness, never above the awake one
reminder=1             flash the status card when a dose is overdue
reminder_h=9           reminder time - no picker in the UI
reminder_m=0
lat=55.6078            weather location
lon=12.9982
rain_pct=40            chance that counts as "take a coat"
transit_key=           Trafiklab key - not in the UI
transit_from=          stop ids
transit_to=
transit_lead=8         minutes you need to reach the stop
transit_start=08:00    departure board window
transit_end=09:30
hue_bridge=            Hue bridge IP - not in the UI
hue_key=               bridge application key, from ./scripts/hue.py --pair
sound_vol=70           volume of the games, 0-100
sound_sync=0           ms the games play earlier than the speaker says
hue_auto=0             daylight curve - the button on the Lights screen
hue_auto_room=Hallway  which room it steers
hue_auto_from=07:00    window; outside it the room is yours
hue_auto_to=22:00      and it switches off here
hue_auto_ramp=30       minutes to reach hue_auto_day from dark
hue_auto_day=80        brightness once the ramp is done
hue_auto_peak=100      brightness at sunset - the darkest useful hour
hue_auto_night=35      brightness as the window closes
hue_auto_cool=200      mirek at the window opening (5000K)
hue_auto_warm=312      mirek at sunset (3200K)
hue_auto_late=312      mirek at the window closing - same as warm,
                       so the evening holds rather than sliding to candle
hue_auto_skip_daylen=16  hours of daylight above which it sits the day out
```

`cat_log.csv` is the record, one event per line, append-only:

```
2026-09-14T08:10,med
2026-09-11T17:53,med
2026-09-09T18:06,vomit
```

Both files are plain text, readable and editable without this app, and
gitignored - they are device data, not source. Paths are overridable with
`CAT_LOG`, `CAT_CFG`, `CAT_IMG`.

*Reset data* renames the log to `archive_YYYYMMDD-HHMM.csv` rather than
deleting it, and `backup.sh` pushes those too: it sits next to *Exit to
shell*, and a confirm dialog should not be the only thing between a
mis-tap and months of history.

*Exit to shell* quits and puts the console back on the panel. The unit is
`Restart=on-failure`, so a clean exit stays stopped. Start it again with
`sudo systemctl start lvglapp`.

## Photos

One photo a day, changing at midnight. Tapping it advances early; the tap
holds until the next midnight. Which photo belongs to which day comes from
the date, not a random draw, so a reboot shows the same picture as the rest
of the day. The running order is shuffled once with a fixed seed rather
than left alphabetical, so a month does not land entirely inside one import
batch.

### Promo videos

Hold the photo and the GB remote promos play full screen, on a loop, until
a tap. They also stop when a dose becomes overdue. `src/promo.c` feeds them
to the Pi's H.264 decoder, which writes the panel's RGB565 directly, so it
needs no player installed and holds 30fps. The clips live in `promo.vid`,
gitignored like the photos. Make it on a Mac:

```sh
swift scripts/promo.swift promo.vid film.mp4 teaser.mp4
scp promo.vid raspi:cat-medicine-dashboard/
```

### Photo files

Photos load at runtime through LVGL's POSIX filesystem driver, *not*
compiled in as C arrays, so changing them needs no rebuild.

**Export to exactly cover the 490x666 window, with no safety margin.**
LVGL only takes its fast blit path when the zoom works out to exactly 256;
a 3% margin put 34 of 47 photos on 249, which runs the per-pixel transform
and tripled the cost of a full home-screen redraw (43ms -> 101ms).
`photo_show()` warns if a photo would upscale.

**Apply EXIF orientation first.** Phone photos are a landscape raster plus
an orientation tag, and `sips -Z` ignores the tag, so pictures arrive
rotated. It is not one fixed rotation either: of 14 photos here, 12 were
orientation 6 (90° clockwise) and 2 were orientation 8 (90° anticlockwise).
Read the tag per photo - a blanket rotation leaves some upside down.

Each photo decodes to 4 bytes per pixel and must fit `LV_MEM_SIZE` (8MB),
so anything over 6MB decoded is skipped with a line on stdout. A stock
phone photo is ~4000x3000, which is 48MB.

`wx_*.png` (weather) load the same
way - LVGL's built-in symbol font has no pill or cloud glyph.

## Games

![Games](docs/games.png)

Made for two 8BitDo Lite 2 controllers, but any gamepad the kernel knows
works. To pair: *Games > Controllers*, then set the switch on the pad to
D and hold its pair button for 3 seconds. After that, pressing Home on the pad
reconnects it. `scripts/pair-pads.sh` does the same from a shell.

**Rumble** needs the switch on S, and those are paired through the USB cable:
plug the pad into the Pi, run `sudo python3 scripts/pair-usb.py` and follow it.
(Over D the Lite 2 has no rumble, and S would not pair over the air here.)

**Sound** plays on a Bluetooth speaker. Hold the speaker's Bluetooth button until
it blinks, open *Games > Speaker* and tap its name; a chime says it works. It is
remembered: later, switch it on, and if it does not connect by itself, tap it
there again. The countdown and the result sound in every game. Pong has more, and a
backing track that gets wilder with the rally and after a smash.

A Bluetooth speaker plays about 0.3 s late, so Pong plays ahead: it works out what
the ball is about to do and sends the sound early. Wall and paddle land on time; a
smash follows the hit by a moment, as the button comes last, and a ball only just
missed may still knock. The volume is in
*Games > Speaker* too. If your speaker is off, *Games > Speaker* has *Earlier* and
*Later*. A cable is another way out: `CAT_SOUND=plughw:Headphones` in `lvglapp.service`.

A or Start opens the games from any screen, Start pauses, Select leaves.
A due dose still shows during a game, once a minute. *How to play* on a game's
card (or Up on a controller) shows its rules; they never open by themselves.

**Pong** is first to 7, two clear, 11 at most. Every return is faster than the
last. The left stick is analog: a small tilt moves the paddle slowly, a full one
as fast as the arrows. Press A as the ball arrives to *smash* it, move as you hit to
curve it. Every return charges the paddle (its white core grows): a plain one
10%, a slide 18, a smash 25, both 35. Charged, L2 + R2 together as the ball
arrives is a *super smash* at four times the speed. Send the ball through an
orb for three balls, a big paddle, a shield, or to slow the other player down. Alone, you play the Pi, which tries
harder as it falls behind.

![Pong](docs/pong.png)

![Leaderboard](docs/leaderboard.png)

After a game whoever makes the top 8 signs the **leaderboard**: pick a name
from last time or type a new one, both players at once. It keeps the date and
who beat whom. *Games > Leaderboard* (or Down on a controller) shows it. It is
a plain file, `scores.csv`, one line per signed game: delete a line to remove
it, then restart. The hourly backup includes it, so keep that repo private:
it has your guests' names in it.

- `src/pads.c` reads the controllers through evdev. The first to connect is
  player 1.
- `src/games.c` holds the games. Each step redraws only the cells that
  changed; a full redraw every step would be far too slow here.
- The main loop runs once per refresh of the panel (60 Hz), and every
  animation moves with it. A frame that takes over 16 ms misses its turn.
- `src/sound.c` makes the sounds in its own thread and hands them to `aplay` and
  bluez-alsa (`deploy.sh` installs it); `src/synth.h` is the instrument, the
  effects and the track.
  `scripts/speaker.sh` searches, pairs and connects.
- `src/pong_core.c` is Pong's rules and `src/scores.h` the leaderboard's file.
  Neither knows about LVGL, so `make test` plays 300 matches.
- `src/tetris_engine.c` is the Dual Pro remote's, unchanged.

## How it works

Everything that touches the network is a **systemd timer that writes a
file**; the UI only ever reads those files. Nothing blocks the LVGL loop,
because a blocking HTTP call inside it freezes the panel for as long as the
network takes - and this Pi's network is the least reliable part of it.

| Timer | Interval | Writes |
|---|---|---|
| `cat-weather` | 20 min | `weather.txt` |
| `cat-transit` | 5 min, inside the window only | `transit.txt` |
| `cat-backup` | hourly | pushes `cat_log.csv` and `scores.csv` |
| `cat-wifi` | 2 min | bounces a wedged link |
| `cat-dim` | at boot | holds the panel dark |
| `cat-hue` | daemon, 2s state / 30s structure | `hue.txt`, reads `hue.cmd` |

`cat-hue` is the one daemon rather than a timer: a light switch that reacts
in five minutes is not a light switch. It is the same file hand-off in both
directions - the UI writes a line to `hue.cmd` and moves its own toggle
immediately, and the next poll confirms it from the bridge. The press feels
instant without a single network call inside the UI.

Stale data is handled rather than hidden: weather older than three hours is
greyed out, and a departure board older than 15 minutes is replaced by the
countdown. A stale departure board is worse than none.

### Daylight automation

Optional, off until the button on the Lights screen arms it. It keeps one
room lit across the day: daylight-white and ramping up when the window
opens, brightest at sunset, warm and dim by the time it closes.

```
07:00  ramp to 80% over 30 min, 5000K
 ...   climbing, warming
19:12  sunset -> 100%, 3200K          <- anchored to the real sunset
22:00  35%, 3200K, then off
```

Three decisions worth knowing about:

**Sunset, not a clock hour.** Malmo runs from a 16:37 sunset in December to
21:55 in June. A fixed-hour curve would be warming the hallway at lunchtime
in winter and still cold at bedtime in summer. Sunrise and sunset come from
the same Open-Meteo call `weather.py` already makes - no second API, and no
almanac table to go stale. If `weather.txt` is missing them the curve falls
back to the midpoint of the window; a stale file is used as-is, because
sunset moves about two minutes a day.

**Brightness peaks at sunset, not at noon.** Indoors the hour before sunset
is the darkest part of the useful day - until then the windows are doing
half the work - so a flat daytime level is either too dim at dusk or
wasteful at midday.

**Touching a light hands the room back to you** until the window next
opens. Re-imposing a curve two minutes after someone reaches for a switch
is what makes people tear these out. That applies however the light was
changed - the panel, the Hue app, a wall switch, a voice assistant. The
panel's own commands are seen directly; everything else is caught by the
room no longer being where the automation left it. Switching the
automation off and on again overrides that and takes the room back
immediately.

Long days opt out entirely: above `hue_auto_skip_daylen` hours of daylight
the room is lit by its own window, which sits out roughly May to early
August here. The button says which of these it is - *on*, *idle, long day*,
*you took over*, *outside hours* - because enabled and doing nothing
otherwise looks identical to broken.

Colour is interpolated in **mireks, not kelvin**: mireks are the
perceptually even unit, so a straight line between two of them looks like a
straight fade. The same line in kelvin crawls at the warm end and races at
the cool one.

`./scripts/hue.py --selftest` checks the curve against real Malmo solstice and
equinox times without needing a bridge.

### Backlight

Held dark from the first line of `main()` and by `cat-dim.service`, which
runs before the console appears. Once `ui_init()` has built the UI, `main()`
fades up to the remembered brightness over ~1.2s, writing sysfs only when
the value actually changes.

Dimming is by the clock, not by idleness. An idle timer used to put the
panel to sleep in the middle of the day, which is exactly when an unlogged
dose most needs to catch someone's eye. It never dims *up*: if the slider
sits below `dim_pct`, that lower value is used.

### Auto brightness

Optional, off by default. The panel hangs on the same wall as the hallway
lamp, so the lamp is a better proxy for how much light is in the room than
any clock: with it on the panel tracks the lamp one-to-one, and follows it
down to a 5% floor when the lamp is off or dimmed. It reads the same
`hue.txt` the Lights screen does, so it costs no extra bridge traffic.

Night dim still wins inside the quiet window, and it never dims *up* -
whichever of the two is lower is what the panel gets. One case goes lower
still: a dark room inside the quiet window drops the panel to a bare glow
(raw 1, the panel's bottom step - twelve times dimmer than the daytime
floor, and one step above off), because the lamp being off
at 3am means nobody is reading it. Any light in the room at all, at any
hour, keeps the normal floor. If the room is
unreachable the panel falls back to the slider rather than guessing dark,
and the Settings row says which of those is happening.

Changes ease in over about a second rather than stepping, which is why
`backlight_set_raw()` skips writes that would not change the value - a
fade otherwise wrote sysfs tens of times a second.

Everything below the config and the labels works in **raw** backlight
units, not percent. Percent cannot express the panel's bottom step (1% of
255 truncates to 2) and it quantises the fade most coarsely exactly where
it should be finest - near zero, one percent is two and a half raw steps.
`cat_cfg.txt` and the UI still speak percent; `src/ui.c` converts at the
edges.

### Power

**Use a good supply.** The Pi this runs on logs `Undervoltage detected!`
and `vcgencmd get_throttled` returns `0x50000` - under-voltage and
throttling have both occurred. It rebooted on its own twice in one evening.

That is the cause of most apparent "wifi drops": the machine is
power-cycling, not losing its association. `cat-wifi.timer` is a safety net
for a wedged link, not a fix for this. Unexpected reboots also corrupt SD
cards, which is why the log is backed up off the device - and why one
brownout truncated a systemd unit to zero bytes, which systemd reads as
*masked*, so the service silently never ran.

## Gotchas

Things that cost real debugging time, kept here so they cost it once:

- **Software rotation only.** `/dev/fb0` is 720x1280; the kernel cmdline
  `rotate=90` rotates console text, not the framebuffer. LVGL gets the
  native size with `LV_DISP_ROT_90 + sw_rotate` and reports 1280x720.
- **Never set `full_refresh` with `sw_rotate`** - `lv_refr.c` bails before
  `flush_cb` and nothing reaches the panel.
- **Raise `LV_DISP_ROT_MAX_BUF` with `DRAW_LINES`.** LVGL rotates in chunks
  and flushes after each; at the 10KB default and 1280px wide that is 4
  rows per pass, so a full redraw was 180 rotate-and-flush cycles - visible
  as a wipe travelling down the screen. Now 3.
- **Touch is found by name**, not `/dev/input/eventN` - the index moves
  across reboots. Ranges come from `EVIOCGABS`; the Goodix reports 0-4095,
  not pixels.
- **Touch coords go to LVGL unrotated** - `indev_pointer_proc()` already
  applies `disp_drv.rotated`.
- **A fast tap can be swallowed.** `touch_read()` drains every pending
  evdev event but LVGL polls every 30ms, so a tap whose press and release
  land in one window reports only "released". `src/touch.h` latches the
  press and defers the release.
- **`lv_obj_create` sets `CLICKABLE` by default** and
  `lv_obj_remove_style_all()` does not clear flags - a decorative child
  centred over a button silently eats its taps.
- **`LV_OBJ_FLAG_PRESS_LOCK`** or LVGL re-searches the object under the
  finger every poll, and a press that drifts clicks whatever it ends over.
- **Gestures do not fire on this touch driver.** Instrumenting showed the
  gesture callbacks never run while click callbacks always do, with a real
  finger and with synthetic evdev input alike. Clearing `SCROLLABLE` off
  the layers made no difference. The rail is driven by taps.
- **The fonts hold ASCII and Latin-1**, and fall back to Montserrat for the
  `LV_SYMBOL_*` glyphs. Anything else renders as a tofu box: add it to the
  range in `scripts/fonts.sh`.
- **Scaling a rounded button needs `LV_COLOR_SCREEN_TRANSP 1`.** Without it
  LVGL cannot make the layer and the button vanishes while pressed.
- **Greys tint in RGB565.** Pick shades whose red, green and blue still match
  after rounding to 5, 6 and 5 bits; `0x262626` comes out green.
- **Objects depend on `lv_conf.h`** in the Makefile - it reshapes LVGL's
  structs, and stale `.o` files link fine and then misbehave.
- **Do not include `lvgl.mk`.** Its first two lines pull in `demos/` and
  `examples/` - 234 object files of music player and benchmark linked into
  your binary. Include the seven `src/*.mk` files instead.

## Layout

```
main.c  Makefile  lv_conf.h      framebuffer + LVGL setup, build
src/       ui.c, the header-only date/touch logic, promo player, games, boot animation, fonts
icons/     button and weather PNGs, loaded at runtime (not compiled in)
scripts/   the timers' work: weather, transit, hue, backup, wifi, deploy
systemd/   one unit per script; deploy.sh installs and verifies them
tests/     the panel-free checks `make test` runs
docs/      screenshots used by this file
```

Data files - `cat_cfg.txt`, `cat_log.csv`, `photos/` and the `.txt`
hand-offs - live at the root and are gitignored. The scripts `cd` to the
root regardless of where they are invoked from, so that stays true.

## Development

```sh
make               # build
make test          # date/schedule maths and the touch latch, no panel needed
./scripts/hue.py --selftest  # the daylight curve, no bridge needed
./scripts/deploy.sh        # pull, rebuild, reinstall units, restart
./scripts/run.sh           # foreground, Ctrl+C to quit - stops the service and unbinds fbcon
```

The `src/gb_*.c` fonts are **generated** by `scripts/fonts.sh`, which needs
the font files from the gb_remote_dual_pro repo.

Two things paint into `/dev/fb0` besides the app: the service itself, and
**fbcon**, the kernel console - `console=tty1` is why kernel messages land
across the design. `lvglapp.service` unbinds it on start and rebinds it on
stop.

Debug knobs, no rebuild needed:

| Variable | Effect |
|---|---|
| `CAT_SCREEN=0`..`5` | open on Today / Calendar / Lights / Vacuum / Settings / Games (returns home after 30s idle) |
| `CAT_POPUP=1` | open the Log event sheet |
| `CAT_TOAST="text"` | pin a toast up |
| `CAT_SOUND=device` | play on this ALSA device instead of the Bluetooth speaker |
| `TOUCH_DEBUG=1` | touch coordinates to stderr |
| `TOUCH_CURSOR=1` | draw a red dot at the pointer |
| `TOUCH_SWAP` / `TOUCH_INVX` / `TOUCH_INVY` | calibration for a differently-mounted panel |

To see what is actually on the panel without being in the room, read the
framebuffer directly - this is how every screenshot here was taken:

```sh
ssh pi 'head -c 1843200 /dev/fb0' > fb.raw    # 720*1280*2 bytes, RGB565
# ...convert, then rotate 90° for landscape
```

## Licence

MIT. The photos of Kim are not included. Exceptions:

- `src/splash_wave.*` comes from gb_remote_dual_pro, PolyForm Noncommercial 1.0.0.
- `src/tetris_engine.*` comes from there too, same licence.
- `src/gb_pad.c` is one glyph from Font Awesome Free, SIL OFL 1.1.
- `src/gb_r*.c`, `src/gb_b*.c` and `src/gb_mark.c` are rendered from Satoshi
  (Indian Type Foundry), ITF Free Font License.
- `src/gb_num*.c` are rendered from Bebas Neue (Dharma Type), SIL OFL 1.1.

## Guest mode

From 31 Dec to 6 Feb the panel shows the time and weather above only two tabs: the hallway and living room
lights, and the vacuum (without the guest bedroom). To try it any other day, `touch guest_mode` in the
project folder on the Pi; `rm guest_mode` goes back. No restart needed.

Taps and light switches are sent to your phone as they happen, and logged to
`activity.csv` (backed up with the cat log). At 21:00 `scripts/guest.py` also
sends the day's counts. It all goes to the
[ntfy](https://ntfy.sh) topic in `cat_cfg.txt` (`ntfy_topic=`). Subscribe to
that topic in the ntfy app. No message means the panel or the wifi is down.

Every minute it also pings the home network and sends the name of any device
not seen before (names come from the router; listed in `wifi_known.txt`). Tell
your guests you log this.
