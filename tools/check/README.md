# Layout checks

Node scripts (Playwright's Chromium) that render the face through the WebAssembly preview
(`src/pkjs/preview-data.js`, rebuilt by `tools/preview/build.sh`) and measure it.

## Rendering

    node render.js SPEC.json OUT.png          # a labelled montage
    RAW=shots.json node render.js SPEC.json OUT.png   # also saves each frame as a data URL

`SPEC.json` is a list of
`{ "label", "time": {now, y, mon, mday, wday, yday, h, m, s}, "weather": [t, lo, hi], "feels",
"rain", "steps", "battery", "hr" (heart rate; -1: no reading), "bt" (0: Bluetooth off), "night" (1, with NightMode 1:
after sunset), "next" ([seconds since the reading, the next day's low, high]),
"settings": { ...messageKey: value } }`. Settings start from the settings page's defaults
(`src/pkjs/config.js`).

Older settings' names (CustomColors, Inverted, CaseColor) still work: specs go through
`src/pkjs/migrate.js`.

For measuring, give each element its own custom colour (ColorTheme custom and, for example,
ColWeekday 0x00FF00 for the steps, ColHours 0x0000FF, ColMinutes 0xFF00FF, ColColon 0xFF0000,
ColHeart 0xFF8800 for the heart rate, ColChg 0xAA00FF for the battery plate and charge, ColPm 0xFFFF00)
so the scripts can tell them apart. Each script's header names the colours it expects.

## Measuring (each reads a RAW file)

- `battery-plate.js`: the battery plate in the border: gaps to the time and the low / high /
  feels-like, the border's line through it.
- `charge-dashes.js`: the charge dashes' clearance from any text (cases at battery 100, then 0).
- `heart-rate.js`: the heart rate's box (x 159 to 193), the heart 4 px over it, its clearances,
  and the status row's P on the time's right edge.
- `top-row.js`: the weekday/day, temperature digits and degree mark share one ink top.
- `icon-gaps.js`: the weather icon's clearance from the day and the temperature.
- `status-row.js`: the status row's items and the gaps between them (integrated panel).
- `clock-room.js`: the time's margins (6 px left and right) and its gaps to the status row and the bottom bar.
- `clock-gaps.js`: gaps between hours, colon and minutes.
- `zoom.js RAW OUT.png x y w h scale [indexes]`: zoomed crops.
- `dump.js RAW index x y w h`: pixels as text, to settle what a zoom can't.
