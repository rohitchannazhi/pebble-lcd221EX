# Layout checks

Node scripts (Playwright's Chromium) that render the face through the WebAssembly preview
(`src/pkjs/preview-data.js`, rebuilt by `tools/preview/build.sh`) and measure it.

## Rendering

    node render.js SPEC.json OUT.png          # a labelled montage
    RAW=shots.json node render.js SPEC.json OUT.png   # also saves each frame as a data URL

`SPEC.json` is a list of
`{ "label", "time": {now, y, mon, mday, wday, yday, h, m, s}, "weather": [t, lo, hi], "feels",
"rain", "steps", "battery", "settings": { ...messageKey: value } }`. Settings start from the
settings page's defaults (`src/pkjs/config.js`).

For measuring, give each element its own custom colour (CustomColors 1 and, for example,
ColWeekday 0x00FF00 for the steps, ColHours 0x0000FF, ColMinutes 0xFF00FF, ColColon 0xFF0000,
ColDate 0xFFFF00 for the battery, ColPm 0x00FFFF) so the scripts can tell them apart.

## Measuring (each reads a RAW file)

- `battery.js`: the battery's gap from the divider, right edge, % alignment and bottom row
  against the low / high / feels-like digits.
- `steps-column.js`: the steps brackets against the time's top and bottom, gaps to the heart
  and the panel. Labels must start with the style name.
- `battery-centre.js`: the battery centred (by solid ink) when not 100, its % on the digits' right.
- `p-pill.js`: the P pill beside the battery's %: gaps and centring.
- `top-row.js`: the weekday/day, temperature digits and degree mark share one ink top.
- `icon-gaps.js`: the weather icon's clearance from the day and the temperature.
- `scale-top.js`: the steps scale's top level with the status row's digits.
- `right-column.js`: temperature on x 197, the steps scale at least 4 px under it and level with the time's
  bottom, and the gap to the battery's %.
- `status-row.js`: the status row's items and the gaps between them (integrated panel).
- `right-edge.js`: the shared right edge (steps scale, PM, battery) and the time-to-scale gap.
- `clock-gaps.js`: gaps between hours, colon and minutes.
- `zoom.js RAW OUT.png x y w h scale [indexes]`: zoomed crops.
- `dump.js RAW index x y w h`: pixels as text, to settle what a zoom can't.
