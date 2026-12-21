# Casio mockup app

A watch face for the **Pebble Time 2** that imitates the look of the Casio W-221H:
a white LCD with 7-segment digits, a dot-matrix weekday and the indicators, between a
black top bezel and bottom bezel.

![LCD 221](docs/watchface.png)

Inverted colors, and the Modern Bold digit style:

![Inverted colors](docs/watchface-inverted.png) ![Modern Bold digits](docs/watchface-font.png)

Version 1.4.0. Pebble Time 2 only (platform `emery`, 200x228 screen). Built and tested with Pebble SDK 4.33.1.

## What it shows

| Area | Content |
|---|---|
| Steps | In the top-left corner, the day's step count on its side, reading up (in thousands from 1,000: `5.2K`, `12K`); under it, down the left of the time, a narrow scale filling up towards your daily goal (a tick every tenth, longer at half and at the goal) |
| Weekday | After the steps: dot-matrix day name and the day of the month (`MON 05`) |
| Weather | Right of the weekday: a picture of the weather (sun, moon, partly cloudy by day or night, cloud, rain, snow, storm, fog) and the current temperature (°C or °F) |
| Time | Large 7-segment digits. During Quiet Time the colon is a line. There is no top bezel: the LCD reaches the top of the screen |
| Low / high / feels like | Today's low and high temperature and the feels-like temperature (Open-Meteo's apparent temperature: the wind chill, or the heat and humidity, counted in) side by side, each after a mark (fading chevrons and a thermometer, triangles and a small thermometer, or LO / HI / FL) with dividers between them |
| Battery | Right of the low / high / feels-like, under the time (no box): the watch's battery level in big digits like theirs, with a small `%` over them (with the weather panel part of the bottom bar, centred in its space unless it's 100). In the Dot matrix styles these digits and the weather panel's are solid blocks, to read on the panel |
| Bottom bezel | A heart and your latest heart rate on the left; on the right a struck-through Bluetooth icon only while the phone is disconnected and, in 12-hour time, a **PM** pill after noon; in the middle the chance of rain while rain is likely. With the weather panel part of the bottom bar there is no bottom bar: these go in a status row under the weekday (the heart rate, then the chance of rain; the Bluetooth icon on a row of its own under it, on the right; PM becomes a P pill beside the battery's %), then a footprint and the step count (in full where it fits, else short: `12K`; PM gives way when even that doesn't fit); at the right edge, from level with the status row down to the time's bottom, a bracketed scale of ten blocks lights up a block for each tenth of the goal |

Notes:

- Battery is reported by the watch in 10% steps, so it moves 100%, 90%, 80%, ...
- Steps come from Pebble Health. Heart rate is the latest reading the watch has; it shows `--` when there is none.
- Weather (the current temperature and today's high and low, for the day where your phone is) is fetched by the phone from [Open-Meteo](https://open-meteo.com) using its location, at start-up and about every 30 minutes. To save battery, the watch only asks while the phone is connected and the last reading is older than 25 minutes (or the high and low are yesterday's), and the phone app waits at least 5 minutes between fetches (25 minutes when the face is merely opened again). The temperature shows `--` if the data is more than 3 hours old, and the high and low until the first reading of the day.
- Unlit segments are drawn as a faint ghost, like a real LCD (can be switched off).
- Every part of the face can be given its own colour (see Settings).
- The Time 2's backlight is colour-capable. By default the watch face leaves it at your normal system colour, but it can tint it instead (amber like the original's LED, one of ten presets, or any of the 64 colours in the app's picker).

## Settings

Open the watch face's settings in the Pebble app. Nothing reaches the watch until you tap **Save**.
**Reset to defaults** (at the top of the page; tap it twice, so a stray tap does nothing) puts every option back to the value below (then tap Save).

A **live preview** stays at the top of the page and redraws the face with the settings as they are
now, before Save (tap it to shrink it). It runs the watch face's own drawing code, so it matches
the watch, except that the system-font text (the 7-segment indicator labels, and bezel texts with
characters the bezel font lacks) uses the phone's bold font in place of Pebble's Gothic, and the battery, steps,
heart rate and weather are sample values.

| Group | Option | Choices (default first) |
|---|---|---|
| Time & date | Time format | **Follow watch** (its 12/24-hour setting), 24-hour, 12-hour |
| | Leading zero in the hour | On (07:05), Off (`7:05`, like the original). 24-hour format only; not shown while 12-hour is selected |
| | Leading zero in 12-hour time | Off. On shows 07:05 instead of 7:05. Not shown while 24-hour is selected |
| | Min / max marks | **Chevrons** (three stacked chevrons fading away from the point: down beside the low, up beside the high; a thermometer beside the feels-like), Triangles (and a small thermometer), LO / HI / FL. Each mark and its number are centred together in their slot (in the segment and dot-matrix styles the digits grow, all three alike, as far as the widest number leaves room; in the font styles they drop a size when a number wouldn't fit), with only the digits the number has (no unlit ones) and a minus only below zero, before the number (above the mark with Triangles, or when a long number leaves no room for it) |
| Temperature | Temperature unit | **Follow watch** (Fahrenheit when the watch uses imperial units, otherwise Celsius), Celsius, Fahrenheit |
| Steps | Daily step goal | 5,000 to 20,000, **10,000**: the top of the steps scale |
| Appearance | Bottom bar color | **Black**, Dark gray, Silver, White, Custom color... (a colour picker): the case, i.e. the bottom bar (and the weather panel when it's part of the bottom bar). Its text turns white or black to stay readable on it; with custom colors, the weather panel's text colour does too where it wouldn't show. Applies with custom colors too |
| | Bottom bar dots | **None**, 25% dots (a lighter shade of the bar colour on a dark bar, a darker one on a light bar), on the weather panel too when it's part of the bottom bar |
| | Inverted colors | Off, On (light digits on a dark LCD, like a negative-display watch; the case keeps its color) |
| | Night mode | Off. When on, from sunset to sunrise (the times come with the weather; until they do, it stays the day theme): a light gray case, a white LCD, black text (no unlit segments), red minutes and heart, dark gray lines and window edge, the weather panel (when part of the bottom bar) black with white numbers, in the Night digit style: **Same as day** (the day's digit style, except the dotted ones, too faint in these colours: 7-segment instead), or any of the other styles; the day's style comes back at sunrise. Custom colors and Inverted colors apply in the day |
| | Digit style | Every number on the LCD (the steps and the bottom bar keep their own text). **7-segment** (the LCD look, with unlit segments, and the dot-matrix weekday); Classic Bold (the same with heavier segments, based on DSEG7 Classic Bold); Dotted segments (the segments made of 2x2 dots, with a dot-matrix weekday and day); Hollow segments (outlined segments, with the weekday row in Modern Bold); Modern Light and Modern Bold (square-cut segments, based on DSEG, with the weekday in 14-segment letters); Dot matrix (5x7 dot-matrix digits like the weekday's letters, and tiny dot letters for the indicators); Dot matrix, dotted clock (the same with the time in dotted segments); Blocky dot matrix (bold blocky 5x7 digits drawn in fine dots, each block 2x2 of them, as in the digitalcuff face's Bold clock; solid blocks where the digits are small); Angular (based on Iceberg; a font, without unlit segments, for every text and number on the LCD); Bebas Neue (a tall condensed font, used like Angular); Teko, Tactical (based on Quantico), Orbital (based on Orbitron, a wide font, so a little smaller) and Squared (based on Squada One): futuristic fonts, used like Angular |
| | Divider lines | **HUD chamfer** (the line over the low / high / feels-like starts with a short tip bent down and ends in a 45° arm down into the divider), Segmented (the same shape in dashes), Ruler ticks (the same shape as a hairline with ticks), Corner brackets (no lines: brackets at the LCD's four corners and at the low / high / feels-like box's). The line stops at the divider, leaving the battery open under the time. The LCD window's top and bottom edges follow the same style (Corner brackets leaves just the four corners) |
| | Window edge | **Match the dividers** (the edge follows the divider style, as above), Center tab (the line steps out around the middle, with the LCD reaching into it), Notched (broken in three places, ends bent inward, with the case filling the cut corners). The LCD window edge colour (Use custom colors) colours every edge style |
| | Chance of rain | On. While rain is possible in the next hour (the higher of this hour's and the next one's chance, from Open-Meteo's hourly forecast, above 0%), a pill with a raindrop and the chance (e.g. `40%`) in the middle of the bottom bezel |
| | Weather panel | **Plain**, Shaded, 25% dots: the background behind the low / high / feels-like, in light gray (dark gray with Inverted colors) or the Weather panel color (Use custom colors); or Part of the bottom bar: the Bottom bar color, or with Use custom colors the Weather panel background color (with the bottom bar's dots, if on) and no window edge between them, the numbers in the weather panel text colour (or the bar's readable black or white without custom colors), a chamfered foot into the bar and a bevel (a lighter line inside its top edge, a darker one inside the divider); with the Center tab edge, the panel's top line runs 3 px lower from the left edge to past the high temperature |
| | Screen background | **Plain**, 25% dots (the unlit segments' colour on a quarter of the background's pixels: light gray dots, or dark gray ones with Inverted colors) |
| | Show unlit segments | On, Off |
| | Backlight color | **System default** (your watch's normal colour), Amber, Warm white, Red, Orange, Yellow, Green, Cyan, Blue, Purple, Pink, **Custom color...** (shows the app's own color picker, the watch's 64 colors) |
| Custom colors | Use custom colors | Off. When on, every part of the face except the case (which keeps its **Bottom bar color**) takes the color chosen below, and **Inverted colors** is ignored. The pickers start out as the normal black-on-white theme |
| | Bottom bezel | Heart, heart rate, chance of rain, PM, BT |
| | LCD panel | LCD window edge (the lines above and below the LCD, in any Window edge style), LCD background, unlit segments and labels |
| | Top row | Steps, weekday and day |
| | Time | Hour digits, colon, minute digits |
| | Bottom row | Weather panel: low / high / feels-like with their arrows and FL; weather panel background (Shaded, 25% dots, or part of the bottom bar); battery; divider lines; temperature (including the degree mark) |
| Alerts | Vibrate on phone disconnect | Double pulse (None, Short, Long, Double, Triple, Heartbeat, SOS) |
| | Vibrate on phone reconnect | Short pulse (same patterns) |

Custom colors: the watch has 64 colors (four levels per channel), so a picked color is rounded to the nearest one. Unlit segments and dots are drawn as a sparse dither of their color (sparser on a dark LCD), so they look paler than the swatch: pick a stronger color for a stronger ghost. The fonts' anti-aliased edges are blended between each text's color and the LCD background, so they stay smooth with any combination. A digit or label with the same color as the LCD background is simply invisible.

There is no vibration during Quiet Time. When the two top-bezel texts are both long, the right
text takes the width it needs and the left one gets the rest: both drop to the smaller size if
the left one doesn't fit, and it is cut with "..." if it still doesn't.

## Building and installing

You need the Pebble command-line tool and SDK (needs Python 3.10 or newer; Python 3.13 via `uv`
is what was used, because a system Python without `ensurepip` cannot create the SDK's virtualenv):

```sh
curl -LsSf https://astral.sh/uv/install.sh | sh          # installs uv
uv tool install pebble-tool --python 3.13
pebble sdk install latest                                # tested with SDK 4.33.1
```

Build (this also installs the JavaScript dependency, `pebble-clay`):

```sh
pebble build          # produces build/<folder name>.pbw
```

The digit-style font and the bezel font in `resources/fonts/*.bin` are pre-rendered and committed; only to change
them, re-run `tools/gen_fonts.py` with the five font files it lists (needs Pillow; where to get
the fonts is in the script), then `tools/preview/build.sh`.

Run it in the emulator, and take a screenshot:

```sh
pebble install --emulator emery
pebble screenshot --emulator emery --no-open screenshot.png
```

Install on the real watch, from this computer, over Wi-Fi:

1. In the Pebble phone app, switch on **Developer Connection** and note the phone's IP address
   (also shown in the phone's Wi-Fi settings). Keep the app open. The phone and computer must
   be on the same network.
2. Run:

   ```sh
   pebble install --phone <phone-ip>
   ```

   "Connection refused" means Developer Connection is off (it switches off when the app is
   closed or the phone sleeps).

Or copy `build/*.pbw` to the phone and open it with the Pebble app. Allow the location permission
(for weather) and the health permission (for steps and heart rate) when asked.

## Releasing

Every push to `main` is built on GitHub (`.github/workflows/build.yml`) and published as the
`build` release: the newest copy is always at
<https://github.com/rohitchannazhi/pebble-lcd221EX/releases/latest/download/LCD221.pbw>.

To make a release copy by hand:

`pebble build` leaves `build/<folder name>.pbw`. The SDK adds a debugging source map to it, and that
map (and some SDK helper comments in it) contains the path of the SDK on the build computer, which
includes your user name. For a copy you are going to share or publish, run:

```sh
python3 tools/strip_pbw.py --deny YourRealName --deny yourhost   # writes build/release.pbw
```

It drops the map, then scans every remaining file for home-directory paths and for any word you
`--deny`, and exits with an error if it finds one. The name the app shows as its author comes from
`author` in `package.json`; the copyright holder is in `LICENSE`.

## What the emulator can't check

The emulator has no Bluetooth link to a phone app, no coloured backlight, no real steps or heart
rate, and it cannot open the settings page. Those need the real watch: the connect/disconnect
vibrations, the backlight colours, live heart rate, and every control on the settings page.

## How it works

| File | What it is |
|---|---|
| `src/c/main.c` | The watch app: drawing, settings, services |
| `src/c/segments.h` | The seven 7-segment outlines (generated, see below) |
| `src/c/segments_dseg.h` | The Modern and Classic Bold styles' 7- and 14-segment outlines and letters (generated by `tools/gen_dseg.py`) |
| `src/pkjs/index.js` | Phone side: weather fetch (Open-Meteo) and the settings page |
| `src/pkjs/config.js` | The settings page layout, defaults and choices (Clay) |
| `src/pkjs/custom-clay.js` | Runs on the settings page: hides options that don't apply, Reset button |
| `tools/gen_segments.py` | Regenerates `segments.h` from the 7-Segment font |
| `tools/gen_dseg.py` | Regenerates `segments_dseg.h` from the DSEG fonts (needs fontTools) |
| `tools/gen_menu_icon.py` | Redraws the 25x25 menu icon (needs Pillow) |
| `tools/strip_pbw.py` | Makes a release copy of the built app with the debugging map removed, and checks it for identifying text |
| `resources/images/menu_icon.png` | The menu icon: the watch face's thumbnail in the Pebble app's list |
| `package.json` | App metadata, permissions, and the app-message keys |

**Drawing.** Everything on the white LCD panel is rasterized straight into the framebuffer
(`draw_lcd()` in `main.c`), which allows what the normal drawing API can't:

- The digits are polygons (the segment outlines of the font, scaled to each digit's box), with their
  bars snapped to whole pixels so every bar has the same thickness. Their edges are vertical and
  horizontal, so plain pixels are sharper than gray-fringed ones. The font digit styles are
  pre-rendered glyphs with anti-aliased edges (`resources/fonts`, `tools/gen_fonts.py`).
- Unlit segments and dots ("ghosts") are drawn with an ordered dither: a number of dots out of 16
  (`GHOST_DENSITY`, fewer in the inverted theme). Inactive indicator labels use the same colour.
- With the 7-segment digits, the indicator labels are drawn with the system font and then squashed in
  the framebuffer to 10 pixels tall, one letter at a time (the row dropped is from inside each letter,
  never from a horizontal bar, so every bar keeps the same thickness).
- The weekday is a 5x5 dot matrix, like the original.
- The bezel text is Chakra Petch, pre-rendered like the digit fonts (`resources/fonts/bezel.bin`):
  capitals 13 px tall in both bezels (22 px tall each). When a bezel's texts don't fit at that
  size, both of them drop to 11 px, then are cut with
  "...". A text with a character the font lacks (an emoji, an accented letter) uses the system
  font (Gothic) instead.
- Colours come from one place, `apply_theme()`, which fills `s_col[]` with one colour per component
  (`ColorId`: `COL_CASE`, `COL_HOURS`, `COL_BT`, ...). Without custom colours that is the normal (black on
  white) or inverted (white on black) theme, with the case black, silver or a custom colour. With "Use custom colors" it is
  whatever the settings page sent (`ColorSettings`, saved under its own persistent key, `COLORS_KEY`, so
  the layout of `Settings` did not change and nobody's saved settings are reset). Drawing functions take the
  colour of their component; the fonts' anti-aliasing shades are mixed from it and the LCD colour (`mix_color()`).

**Layout.** All positions are constants in the "Drawing" section of `main.c` (`LCD_*`, `BOX_*`,
`TIME_*`, `ROW3_*`, `RANGE_*`, `TEMP_*`, `BOTTOM_CAP`). There is one function per screen area
(`draw_time`, `draw_temperature_range`, `draw_temperature`, `draw_indicators`, `draw_top_bezel`, ...).

**Data flow.** The phone sends the temperature as the `Temp` message, in tenths of a degree Celsius (the watch converts it to the unit shown); the watch asks for a refresh
with `RequestWeather`. Settings from the settings page arrive as messages named after the
`messageKey`s in `config.js`, are copied into the `Settings` struct and saved with `persist_write_data`.
Ticks come once a minute. The step count is read on each minute tick, and heart rate redraws the face only when the reading changes.

## Changing things

**Look:** the layout constants above; `GHOST_DENSITY` and `GHOST_DENSITY_INVERTED` (higher =
brighter unlit segments; 8 is a checkerboard); `LABEL_H` and `LABEL_OFF_DENSITY_INVERTED`
for the indicator labels; and the colours themselves in `apply_theme()`.

**Adding a colour:** add an entry to `ColorId`, `COLOR_DEFAULTS` and `color_key()` in `main.c` (same
position in all three), the key to `messageKeys` in `package.json` (then `pebble clean`), a `colorItem(...)`
line to the "Custom colors" section of `config.js`, and use `s_col[COL_...]` where it is drawn. Each colour
costs 11 bytes in the settings message; the inbox is 1024 bytes (`app_message_open` in `init()`).

**Adding a setting** (all six steps are needed):

1. Add the item to `src/pkjs/config.js` with a `messageKey` and a `defaultValue`.
2. Add the same key to `messageKeys` in `package.json`, then run `pebble clean` (the key
   constants are generated at build time and are stale otherwise).
3. Add a field to the `Settings` struct in `main.c` (keep its groups in the order of the settings
   page), its default in `init()`, and read it in `inbox_handler()`. A full Save arrives as one app
   message: it is about 230 bytes with plain text and over 400 with emoji in the custom texts, and
   the watch's inbox is 512 bytes (`app_message_open` in `init()`), so raise that if you add much.
4. Increase `SETTINGS_KEY`. Saved settings from the old layout are then ignored (everyone's settings
   reset once), which is safer than misreading them. The same goes for `WEATHER_KEY` and `Weather`.
5. Use the value where it is drawn or acted on.
6. Run `tools/preview/build.sh` (below) so the settings page's preview knows it too.

**Live preview:** `src/pkjs/preview-data.js` is generated: `main.c` built as WebAssembly, with
`tools/preview/preview.c` standing in for the Pebble SDK, plus the digit fonts. The settings page
(`custom-clay.js`) runs it. After changing `main.c` or the fonts, rebuild it and commit the result
(CloudPebble only bundles the file):

```sh
tools/preview/build.sh     # needs: clang with the wasm32 target, wasm-ld, node
```

**Thumbnail:** the Pebble app's watchface list shows the app's menu icon (`menuIcon` in
`package.json`), including for sideloaded apps. Without one the entry has a blank thumbnail.
To change it, edit `tools/gen_menu_icon.py` and run it.

**Segment shapes:** `segments.h` is generated. To regenerate it:

```sh
curl -sLo /tmp/7segment.ttf https://torinak.com/font/7segment.ttf
python3 tools/gen_segments.py /tmp/7segment.ttf     # needs: pip install fonttools
```

`segments_dseg.h` (the Modern styles) is generated from the DSEG release
(<https://github.com/keshikan/DSEG/releases>, unzipped):

```sh
python3 tools/gen_dseg.py fonts-DSEG_v046/          # needs: pip install fonttools
```

**Checking a change without a watch:** build, install to the emulator and compare screenshots. Any
change that should not alter the picture (a refactor) can be verified by taking the same
screenshots before and after with the time, weather and settings forced to fixed values, and
comparing them pixel by pixel.

## Credits and licences

- The digit shapes are the segment outlines of the **7-Segment** font by **Jan Bobrowski**
  (<https://torinak.com/font/7-segment>), SIL Open Font License 1.1.
- This watch face was made with the help of **Claude**, an AI assistant from Anthropic, which wrote and tested
  much of the code. The design and the decisions are the author's.
- The settings page uses **pebble-clay** (MIT). Weather data is from **Open-Meteo** (CC BY 4.0).
- Casio and W-221H are trademarks of Casio Computer Co., Ltd.; this watch face is an unofficial
  tribute and is not affiliated with Casio or Pebble.

Full details and licence texts: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) and [`LICENSES/`](LICENSES/).

This project's own code is released under the [MIT licence](LICENSE). The third-party
parts above keep their own licences.
