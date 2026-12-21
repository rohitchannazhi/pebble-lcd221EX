# Working on LCD 221

## Alignment is a requirement, not a request

Every element must line up with its neighbours, every time, without being asked:

- **Edges share lines.** Items stacked in a column share a left or right edge (measured by their
  ink, not their glyph boxes). Items side by side share a baseline or bottom row. Something centred
  over something else is centred on its ink.
- **Clearance.** At least 4 px between unrelated elements (6 px between the battery and the
  divider). Nothing may touch or overlap, in any digit style, at any time of day, with any value
  (steps 0 to 6 digits, battery 5 to 100, temperatures with minus signs).
- **Steady.** Positions must not jump as digits change. Align to a stable reference: the digit
  box, or the rows most of a font's digits share. Do not align to the current digits' ink.
- **Measure on the watch, not by guessing.** When a position depends on what a font draws, the
  face draws it, measures it and wipes it (see `save_rect` / `saved_ink` in `src/c/main.c`).

### Layout (the only one: the low / high / feels-like in the bottom bar, a status row under the weekday)

- Left edge: weekday, heart (status row) and the time's first digit box all start at x 4.
- Right edge (x 197): the temperature's degree mark, the steps scale and the battery's % (or, at 100
  in a wide font, FULL). Below 100 the battery digits are centred (by their solid ink, within 1 px)
  in the room 100 fills, x 163 to 197.
- PM is a P pill 4 px left of the %, 4 px over the battery digits; the % is centred on the pill's
  rows (it stays there in the morning and in 24-hour time). With FULL, the pill is on the right edge.
- Top row: the weekday, day, temperature digits and degree mark share one ink top (the temperature
  is moved to the weekday's measured top).
- The time's right edge: the Bluetooth-off icon (on its own row, centred between the status row's
  bottom and the time's top). The status row has no PM in this layout.
- The steps scale runs from level with the status row's digits' top (heart rate, steps) to level
  with the time's bottom row (at least 4 px under the temperature): ten blocks (a tenth of the goal each), 3 px apart and 3 px inside the brackets; at least
  8 px between it and the battery's %.
- Status row gaps are 8 px of visible ink (bezel_ink_width; the rain pill's padding counts only when
  the pill shows): heart rate, rain, steps (feet icon + count), PM. The count is the full
  number at the heart rate's size, else at the rain's, else the short form; if none fits, PM is
  left out; last, the short form without the icon.
- The clock sits as high as the Bluetooth-off row above it allows (4 px clear each side of the icon in
  the segment styles); the steps scale's bottom and the Bluetooth row follow it.
- The battery stands on the low / high / feels-like digits' bottom row.

## Check before showing a preview

Every item lines up on BOTH axes with whatever shares its row or column: tops, bottoms, left and right
edges, by measured ink. Check every row and column on the face, not only the one being changed:
top row tops (`top-row.js`), icon gaps (`icon-gaps.js`), right column (`right-column.js`), status
row gaps (`status-row.js`), battery (`battery.js`, `battery-centre.js`, `p-pill.js`), clock gaps (`clock-gaps.js`).

Run the checks in `tools/check` (see its README) across all 15 digit styles (Blocky included), 12 and 24 hour,
several times (00:00, 01:47, 11:11, 20:08, 23:59) and extreme values. Fix anything they flag,
then look at a zoomed render. Do not show the user a layout you haven't measured.

Always include the standard themes in previews: the user's watch (bebas, 12h, silver, triangles,
tab edge, custom colors, ColMinutes 0xAA5555, ColBadge 0xFF0000, weather panel part of the bottom
bar), the black case default, and the black case inverted.

## Workflow

- Previews go to the scratchpad, not the repo.
- Commit locally; push to main only when the user says "push". After the push, wait for the
  GitHub Actions build, download `LCD221.pbw` from the "build" release and send it to the user.
- `tools/preview/build.sh` rebuilds the WebAssembly preview (`src/pkjs/preview-data.js`); commit
  it with the C change.
- The Pebble SDK builds with -Werror: compile `tools/preview/preview.c` with clang
  `-Wall -Wextra` before pushing.
