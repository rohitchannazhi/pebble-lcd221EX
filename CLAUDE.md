# Working on LCD 221

## Alignment is a requirement, not a request

Every element must line up with its neighbours, every time, without being asked:

- **Edges share lines.** Items stacked in a column share a left or right edge (measured by their
  ink, not their glyph boxes). Items side by side share a baseline or bottom row. Something centred
  over something else is centred on its ink.
- **Clearance.** At least 4 px between unrelated elements (6 px between the heart rate and the
  divider where it fits). Nothing may touch or overlap, in any digit style, at any time of day, with any value
  (steps 0 to 6 digits, battery 5 to 100, heart rate -- to 3 digits, temperatures with minus signs).
- **Steady.** Positions must not jump as digits change. Align to a stable reference: the digit
  box, or the rows most of a font's digits share. Do not align to the current digits' ink.
- **Measure on the watch, not by guessing.** When a position depends on what a font draws, the
  face draws it, measures it and wipes it (see `save_rect` / `saved_ink` in `src/c/main.c`).

### Layout (the only one: the low / high / feels-like in the bottom bar, a status row under the weekday)

- Left edge: weekday, the status row's first item and the time's first digit box all start at x 6
  (SIDE_MARGIN; a font's weekday by its first letter's ink).
- Right edge (x 193, the same 6 px margin): the temperature's degree mark, the heart and the heart rate (three digits; one
  or two are centred by their solid ink, within 1 px, in x 162 to 193; three may start at x 159).
- The time spans x 6 to 193 (6 px from each edge of the screen; its digit boxes 37 x 78, a font's
  digits 74 px tall), between the status row's pills and the battery plate: 6 px above and 7 below
  in the segment styles (the plate can't go lower: it keeps 5 px over the low / high / feels-like). The P pill (status row, 12-hour time after noon) ends on the
  time's measured right edge.
- Top row: the weekday, day, temperature digits and degree mark share one ink top (the temperature
  is moved to the weekday's measured top).
- Status row gaps are 8 px of visible ink (bezel_ink_width; the rain pill's padding counts only when
  the pill shows): rain, steps (feet icon + count), Bluetooth off (struck through), P. The count is
  the full number at the status row's size, else at the rain's, else the short form; last, the short
  form without the icon.
- The bottom bar's border runs from the screen's left edge along the top of the low / high /
  feels-like, down a 45-degree arm and the divider to the screen's bottom. The battery is part of it:
  its % (the status row's size) on a rectangular plate (corners rounded 2 px) (2 px over and under the label, 4 px beside it;
  fixed width, sized for 100%) set into the line, centred on it unless that comes within 4 px of the
  time's ink (faint edges included) or 5 px of the low / high / feels-like; and ten dashes of one pitch along
  the path (one left of the plate, 4 px either side of the plate, nine after it, 2 px gaps; the
  remainder of the path widens the plate's side padding), a
  charged dash being the border 4 px thick (1 px either side of it).
- The heart rate stands on the low / high / feels-like digits' bottom row, the heart 4 px over it.

## Settings page

- Every colour is in the Colors section, by place on the face from the top down; everything else is
  with the part it changes. A new colour goes there, with a default that is what gets drawn.
- Renaming, merging or removing a setting or a choice needs a line in `src/pkjs/migrate.js`, or people
  lose what they saved (or see a blank list).

## Check before showing a preview

Every item lines up on BOTH axes with whatever shares its row or column: tops, bottoms, left and right
edges, by measured ink. Check every row and column on the face, not only the one being changed:
top row tops (`top-row.js`), icon gaps (`icon-gaps.js`), clock room (`clock-room.js`), status
row gaps (`status-row.js`), battery plate (`battery-plate.js`), charge dashes (`charge-dashes.js`), heart
rate (`heart-rate.js`), clock gaps (`clock-gaps.js`).

Run the checks in `tools/check` (see its README) across all 10 digit styles (Blocky included), 12 and 24 hour,
several times (00:00, 01:47, 11:11, 20:08, 23:59) and extreme values. Fix anything they flag,
then look at a zoomed render. Do not show the user a layout you haven't measured.

Render previews in the black theme below (the dotted dot-matrix clock on black, white bottom bar, blue
border) by default, varying only what is being compared (e.g. the digit style). Also include the standard themes in previews: the user's watch (bebas, 12h, ColorTheme custom,
BarColor 0xAAAAAA, triangles, EdgeStyle tab, ColTopRight and ColSig 0x000000, ColMinutes 0xAA5555,
ColBadge 0xFF0000), the black case default, the black case inverted, and the dotted dot-matrix clock on black
(DigitStyle matrixdot, ColorTheme custom, BarColor 0xFFFFFF, ColLcd 0x000000,
ColRules 0x0000FF for a blue border, ColSig 0x0000FF for blue divider lines, the text white,
ColBadge 0xFF0000).

## Workflow

- Previews go to the scratchpad, not the repo.
- Commit locally; push to main only when the user says "push". After the push, wait for the
  GitHub Actions build, download `LCD221.pbw` from the "build" release and send it to the user.
- `tools/preview/build.sh` rebuilds the WebAssembly preview (`src/pkjs/preview-data.js`); commit
  it with the C change.
- The Pebble SDK builds with -Werror: compile `tools/preview/preview.c` with clang
  `-Wall -Wextra` before pushing.
