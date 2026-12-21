// LCD 221: a watch face for the Pebble Time 2 (emery, 200x228) that imitates
// the Casio W-221H: a white "LCD" with 7-segment digits, a dot-matrix weekday and
// the indicators, between a top and a bottom bezel.
//
// Everything on the LCD panel is rasterized straight into the framebuffer, which
// allows things the drawing API can't do: polygon segments snapped to whole pixels,
// anti-aliased font glyphs, and faint "ghost" segments for the unlit parts (a sparse
// ordered dither). Only the bezel text and indicator labels go through the regular
// text API.
//
// File map (search for the "----" section banners):
//   raster primitives  span/fill and the ghost dither
//   7-segment digits   polygon fill, digits (outlines: segments.h)
//   dot-matrix glyphs  weekday letters, small symbols
//   data helpers       weather, steps, heart rate, theme, backlight
//   drawing            layout constants, text helpers, one function per screen area
//   services           ticks, battery, Bluetooth vibration, phone messages
//   lifecycle          init / deinit
//
// Settings arrive from the phone (src/pkjs/config.js) as app messages and are
// persisted; bump SETTINGS_KEY whenever the layout of existing Settings fields changes.

#include <pebble.h>
#include "segments.h"
#include "segments_dseg.h"

// Persistent storage keys. Each must differ from the others (and from any older value of another).
#define SETTINGS_KEY 19  // bumped whenever Settings changes layout (older saves are then ignored)
#define SETTINGS_KEY_SHARED 18  // a build saved Settings here by mistake, over the colours: see init()
#define WEATHER_KEY 6  // bumped whenever Weather changes layout
#define COLORS_KEY 18  // ColorSettings, persisted apart from Settings so old saves stay valid
_Static_assert(SETTINGS_KEY != COLORS_KEY && SETTINGS_KEY != WEATHER_KEY && WEATHER_KEY != COLORS_KEY,
               "two kinds of saved data share a key");
#define WEATHER_MAX_AGE (3 * 60 * 60)
#define WEATHER_REFRESH_MIN 30

#define BACKLIGHT_SYSTEM 0xFFFFFFFFu  // the user's normal backlight colour
#define BACKLIGHT_CUSTOM 0xFFFFFFFEu  // use backlight_custom

// Vibration patterns selectable for phone connect/disconnect.
typedef enum {
  VIBE_NONE, VIBE_SHORT, VIBE_LONG, VIBE_DOUBLE, VIBE_TRIPLE, VIBE_HEARTBEAT, VIBE_SOS, VIBE_COUNT
} VibeChoice;

// Time format and temperature unit: follow the watch, or force one.
enum { FORMAT_AUTO = 0, FORMAT_24H = 1, FORMAT_12H = 2 };
enum { UNIT_AUTO = 0, UNIT_C = 1, UNIT_F = 2 };

// Digit styles: the 7-segment digits, or a font for every text and number on the LCD.
// Digit styles (the values are saved). All but the pre-rendered fonts (DIGITS_ICEBERG, DIGITS_BEBAS,
// DIGITS_QUANTICO, DIGITS_TEKO, DIGITS_ORBITRON, DIGITS_SQUADA) are drawn by the code: 7-segment digits whose segments are solid, dotted or hollow, in the
// 7-Segment font's shapes or the Modern and Classic Bold ones (segments_dseg.h); or dot-matrix
// digits like the weekday's letters (DIGITS_MATRIX_DOTTED: with the time in dotted segments).
// See use_digits().
enum { DIGITS_SEGMENT = 0, DIGITS_DOTTED = 1, DIGITS_HOLLOW = 2, DIGITS_ICEBERG = 3, DIGITS_MODERN_LIGHT = 4,
       DIGITS_MATRIX = 5, DIGITS_MATRIX_DOTTED = 6, DIGITS_MODERN_BOLD = 7, DIGITS_CLASSIC_BOLD = 8,
       DIGITS_BEBAS = 9, DIGITS_QUANTICO = 10, DIGITS_TEKO = 11, DIGITS_ORBITRON = 12, DIGITS_SQUADA = 13,
       DIGITS_BLOCKY = 14, DIGITS_COUNT };
// Divider line styles.
enum { LINES_SOLID = 0, LINES_SEGMENTED = 1, LINES_RULER = 2, LINES_BRACKETS = 3, LINES_HUD = 4, LINES_COUNT };

// The LCD window's top and bottom edges: like the dividers, or a style of their own.
enum { EDGE_MATCH = 0, EDGE_TAB = 1, EDGE_NOTCHED = 2, EDGE_COUNT };

// What marks today's low and high: fading chevrons (MARKS_TALL), triangles, or LO / HI.
enum { MARKS_TALL = 0, MARKS_TRIANGLES = 1, MARKS_LOHI = 2, MARKS_COUNT };


// Everything the settings page controls, grouped and ordered like the page itself
// (config.js). Saved with persist_write_data: bump SETTINGS_KEY when it changes.
typedef struct {
  // Time & date
  uint8_t time_format;         // FORMAT_AUTO follows the watch's 12/24-hour setting
  bool hour_no_zero;           // 24-hour time has no leading zero (7:05, like the original)
  bool pm_in_box;              // 12-hour time has a leading zero (07:05)
  uint8_t range_marks;         // MARKS_TALL, MARKS_TRIANGLES or MARKS_LOHI: what marks the low and the high
  uint8_t temp_unit;           // UNIT_AUTO follows the watch's measurement system
  // Top bezel
  // (The top bezel's, gone: kept so older saves still line up.)
  bool unused_show_battery;
  char unused_top_left[20];
  bool unused_show_steps;
  char unused_top_right[20];
  // Bottom bezel
  char unused_bezel_label[16];  // (was the bottom bezel's text label)
  // Appearance
  bool silver;                 // silver case instead of black (unless case_custom)
  bool inverted;               // light digits on a dark LCD
  uint8_t digit_style;         // DIGITS_SEGMENT, or one of the pre-rendered fonts
  uint8_t line_style;          // LINES_HUD, ... (the dividers in the bottom part of the LCD; LINES_SOLID
                               // is gone: older saves' becomes LINES_HUD)
  uint8_t edge_style;          // EDGE_MATCH (the divider style's edge) or one of the window edge styles
  uint8_t unused_indicator_style;  // (was pills, active only or icons for BT and PM)
  bool ghosts;                 // show faint unlit segments
  uint32_t backlight;          // 0xRRGGBB tint, BACKLIGHT_SYSTEM, or BACKLIGHT_CUSTOM
  uint32_t backlight_custom;   // 0xRRGGBB, from the settings page's colour picker
  // Alerts
  uint8_t vibe_disconnect;     // VibeChoice played when the phone disconnects
  uint8_t vibe_connect;        // VibeChoice played when it reconnects
  // Appearance, added later in what was the struct's padding (older saves: see init())
  uint8_t case_custom;         // 1: the case in case_argb instead of black or silver
  uint8_t case_argb;           // GColor8 of the custom case colour
  // Added after that (older saves are shorter: these keep their defaults)
  uint8_t unused_weather_box;  // (was the "Weather layout" switch: that layout is the only one now)
  uint8_t lcd_dots;            // 1: the LCD background dotted (25%) in the unlit segments' colour
  uint8_t unused_sun;          // (was the next sunrise or sunset on the bottom bezel)
  uint8_t unused_phone_battery;  // (was the phone's battery level in the top bezel's middle)
  uint8_t night_mode;          // 1: the night colours from sunset to sunrise (see apply_theme)
  uint8_t show_rain;           // 1: the chance of rain (e.g. 40%) on the bottom bezel
  uint8_t night_digits;        // night mode's digit style + 1, or 0: the day's (see digit_style)
  uint16_t steps_goal;         // the steps scale's top (0 in older saves: STEPS_GOAL_DEFAULT)
  uint8_t weather_panel;       // the low / high / feels-like box's background: PANEL_PLAIN, ...
  uint8_t bottom_dots;         // 1: the bottom bezel textured with 25% dots (see bezel_dot_color)
  uint8_t panel_grain;         // (unused: the weather panel as part of the bottom bar takes bottom_dots)
} Settings;

typedef struct {
  int16_t temp;                // tenths of a degree Celsius
  time_t updated;
  int16_t temp_min, temp_max;  // today's low and high, tenths of a degree Celsius
  uint8_t has_range;           // 1: temp_min/temp_max came with the last reading
  // Added after that (older saves are shorter: these stay 0)
  uint8_t condition;           // WX_NONE or the picture for the current weather (the weather layout)
  time_t sun[4];               // today's sunrise and sunset, then tomorrow's (0: not known)
  uint8_t rain;                // the chance of rain in the next hour (percent) + 1; 0: not known
  uint8_t has_feels;           // 1: feels came with the last reading
  int16_t feels;               // the feels-like temperature, tenths of a degree Celsius
} Weather;

// The weather layout's pictures (sent by the phone as "Condition", from Open-Meteo's weather code).
enum { WX_NONE = 0, WX_SUN, WX_MOON, WX_PARTLY, WX_PARTLY_NIGHT, WX_CLOUD, WX_RAIN, WX_SNOW, WX_STORM, WX_FOG,
       WX_COUNT };

// Every part of the face whose colour can be chosen on the settings page ("Custom colors").
// The order is the order of color_key() and COLOR_DEFAULTS below.
typedef enum {
  COL_CASE, COL_PANEL, COL_TOP_RIGHT, COL_BADGE, COL_HEART, COL_LABEL,  // the case, the bottom bezel, and the weather
                                                                           // panel: its background (in the old top-left
                                                                           // text's slot) and its numbers, arrows and FL
                                                                           // (COL_TOP_RIGHT, the old top-right text's)
  COL_EDGE, COL_LCD, COL_UNLIT,                                            // the LCD window
  COL_WEEKDAY, COL_FRAME, COL_BT, COL_CHG, COL_SIG, COL_MUTE,              // top row (COL_BT: the bottom bezel's; FRAME, CHG, SIG, MUTE unused)
  COL_HOURS, COL_COLON, COL_MINUTES, COL_PM,                               // the time
  COL_DST, COL_DATE, COL_RULES, COL_RIGHT,                                 // bottom row of the LCD (COL_DST: unused)
  COL_COUNT
} ColorId;

// The custom colours as chosen on the settings page. Own persistent key, so adding them
// did not change the layout of Settings. Colours are stored as GColor8 values (argb).
typedef struct {
  uint8_t enabled;             // 1: use argb[] instead of the black/silver and inverted themes
  uint8_t argb[COL_COUNT];
} ColorSettings;

// The normal theme (black ink on a white LCD, black case), which is what the settings page
// shows until a colour is changed.
static const uint8_t COLOR_DEFAULTS[COL_COUNT] = {
  [COL_CASE] = GColorBlackARGB8,
  [COL_PANEL] = GColorLightGrayARGB8, [COL_TOP_RIGHT] = GColorBlackARGB8,
  [COL_BADGE] = GColorWhiteARGB8, [COL_HEART] = GColorWhiteARGB8, [COL_LABEL] = GColorWhiteARGB8,
  [COL_EDGE] = GColorBlackARGB8, [COL_LCD] = GColorWhiteARGB8, [COL_UNLIT] = GColorLightGrayARGB8,
  [COL_WEEKDAY] = GColorBlackARGB8, [COL_FRAME] = GColorBlackARGB8, [COL_BT] = GColorWhiteARGB8,
  [COL_CHG] = GColorBlackARGB8, [COL_SIG] = GColorBlackARGB8, [COL_MUTE] = GColorBlackARGB8,
  [COL_HOURS] = GColorBlackARGB8, [COL_COLON] = GColorBlackARGB8, [COL_MINUTES] = GColorBlackARGB8,
  [COL_PM] = GColorWhiteARGB8,
  [COL_DST] = GColorBlackARGB8, [COL_DATE] = GColorBlackARGB8, [COL_RULES] = GColorBlackARGB8,
  [COL_RIGHT] = GColorBlackARGB8,
};

// The app-message key of each colour (the same order as ColorId). The SDK declares the
// MESSAGE_KEY_* names as variables, not constants, so this cannot be a static initializer.
static uint32_t color_key(int i) {
  const uint32_t keys[COL_COUNT] = {
    MESSAGE_KEY_ColCase, MESSAGE_KEY_ColTopLeft, MESSAGE_KEY_ColTopRight, MESSAGE_KEY_ColBadge,
    MESSAGE_KEY_ColHeart, MESSAGE_KEY_ColLabel, MESSAGE_KEY_ColEdge, MESSAGE_KEY_ColLcd,
    MESSAGE_KEY_ColUnlit, MESSAGE_KEY_ColWeekday, MESSAGE_KEY_ColFrame, MESSAGE_KEY_ColBt,
    MESSAGE_KEY_ColChg, MESSAGE_KEY_ColSig, MESSAGE_KEY_ColMute, MESSAGE_KEY_ColHours,
    MESSAGE_KEY_ColColon, MESSAGE_KEY_ColMinutes, MESSAGE_KEY_ColPm, MESSAGE_KEY_ColDst,
    MESSAGE_KEY_ColDate, MESSAGE_KEY_ColRules, MESSAGE_KEY_ColRight,
  };
  return keys[i];
}

// (COL_FRAME, the old indicator grid's outline, and COL_SIG, the hourly chime's indicator, are
// no longer drawn; they stay so saved colours keep their places.)

static Window *s_window;
static Layer *s_canvas;
static GBitmap *s_fb;

static Settings s_settings;
static ColorSettings s_colors;
static Weather s_weather;
static time_t s_weather_saved;       // when s_weather was last written to persistent storage
static bool s_quiet;                 // Quiet Time, read once per redraw
static bool s_night;                 // night mode's colours (and digits) are on: see apply_theme

// The digit style to draw: the chosen one, or at night (night mode) the Night digit style; with
// that left as the day's, the dotted ones (too faint in the night colours) become the 7-segment
// digits. (The settings themselves stay: the day's style is back at sunrise.)
static bool dotted_style(int st) {
  return st == DIGITS_DOTTED || st == DIGITS_MATRIX || st == DIGITS_MATRIX_DOTTED || st == DIGITS_BLOCKY;
}
static int digit_style(void) {
  const int st = s_settings.digit_style;
  if (!s_night) return st;
  if (s_settings.night_digits) return s_settings.night_digits - 1;
  return dotted_style(st) ? DIGITS_SEGMENT : st;
}
static struct tm s_now;
static BatteryChargeState s_battery;
static bool s_connected;
static int s_steps = -1;
static int s_hr = -1;  // latest heart rate in BPM, -1 if unavailable

// Theme (see apply_theme). Normal: black ink on a white LCD. Inverted: white ink
// on a black LCD. Custom colors: whatever the settings page says. Either way every
// component has its own colour in s_col[].
static GColor s_col[COL_COUNT];
static GColor s_lcd;                 // the LCD's background (= s_col[COL_LCD])
static GColor s_ghost;               // unlit segments and dots, drawn dithered (= s_col[COL_UNLIT])
static int s_ghost_density;          // dot density of s_ghost, out of DENSITY_FULL

// ---------------------------------------------------------------------------
// Framebuffer raster primitives

// Dithering: a shape is drawn as a dot pattern whose density is a number out of
// DENSITY_FULL (a pixel is drawn when its 4x4 Bayer threshold is below it), so
// 4 = 25%, 8 = 50% (checkerboard) and 16 = solid.
#define DENSITY_FULL 16
// Unlit segments and dots ("ghosts"). The inverted theme uses fewer dots, because
// light dots on black look brighter than dark dots on white.
#define GHOST_DENSITY 7
#define GHOST_DENSITY_INVERTED 4
static const uint8_t BAYER4[4][4] = {
  { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 },
};

static void span(int y, int x0, int x1, GColor c, bool dither) {
  if (y < 0 || y >= PBL_DISPLAY_HEIGHT) return;
  GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, y);
  if (x0 < row.min_x) x0 = row.min_x;
  if (x1 > row.max_x) x1 = row.max_x;
  for (int x = x0; x <= x1; x++) {
    if (!dither || BAYER4[y & 3][x & 3] < s_ghost_density) row.data[x] = c.argb;
  }
}

static void fill(int x, int y, int w, int h, GColor c, bool dither) {
  for (int r = 0; r < h; r++) span(y + r, x, x + w - 1, c, dither);
}

// ---------------------------------------------------------------------------
// 7-segment digits

enum { SEG_A = 1, SEG_B = 2, SEG_C = 4, SEG_D = 8, SEG_E = 16, SEG_F = 32, SEG_G = 64 };
#define DIGIT_BLANK -1
#define DIGIT_MINUS 10

static const uint8_t DIGIT_SEGS[] = {
  SEG_A | SEG_B | SEG_C | SEG_D | SEG_E | SEG_F,          // 0
  SEG_B | SEG_C,                                          // 1
  SEG_A | SEG_B | SEG_G | SEG_E | SEG_D,                  // 2
  SEG_A | SEG_B | SEG_G | SEG_C | SEG_D,                  // 3
  SEG_F | SEG_G | SEG_B | SEG_C,                          // 4
  SEG_A | SEG_F | SEG_G | SEG_C | SEG_D,                  // 5
  SEG_A | SEG_F | SEG_G | SEG_E | SEG_C | SEG_D,          // 6
  SEG_A | SEG_B | SEG_C,                                  // 7
  0x7F,                                                   // 8
  SEG_A | SEG_B | SEG_C | SEG_D | SEG_F | SEG_G,          // 9
  SEG_G,                                                  // minus
};

static int floor_div(int32_t a, int32_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

// Maps a 0..1000 coordinate to whole pixels so that every bar of a digit
// has the same thickness (plain scaling gives bars of 8 and 9 pixels side by side).
// `knots` are the bar edges in font units and `px` where they land, in pixels.
static int snap_axis(int v, int size, const int16_t *knots, const int *px, int count) {
  int k = 0;
  while (k + 2 < count && v > knots[k + 1]) k++;
  int a = k == 0 ? 0 : px[k], b = px[k + 1];
  int ka = k == 0 ? 0 : knots[k], kb = knots[k + 1];
  int64_t at = a * 1000 + (kb == ka ? 0 : (int64_t)(v - ka) * (b - a) * 1000 / (kb - ka));
  return (int)((at + size / 2) / size);  // font units of the snapped pixel position
}

static void snap_poly(int w, int h, const int16_t *pts, int n, int16_t *out) {
  static const int16_t KX[] = { 0, 243, 756, 1000 };
  static const int16_t KY[] = { 0, 125, 438, 562, 875, 1000 };
  int tv = (244 * w + 500) / 1000, th = (125 * h + 500) / 1000;
  int tg = ((h - th) & 1) ? th - 1 : th;
  int px[4] = { 0, tv, w - tv, w };
  int py[6] = { 0, th, (h - tg) / 2, (h + tg) / 2, h - th, h };
  for (int i = 0; i < n; i++) {
    int xp = snap_axis(pts[2 * i], w, KX, px, 4);
    int yp = snap_axis(pts[2 * i + 1], h, KY, py, 6);
    out[2 * i] = (int16_t)xp;
    out[2 * i + 1] = (int16_t)yp;
  }
}

// The rows (0..h-1) a polygon given in 0..1000 coordinates can touch, with a row of margin:
// segments cover only 12-48% of a digit's height, so most rows need no scanning at all.
static void poly_rows(const int16_t *pts, int n, int h, int *first, int *last) {
  int lo = 1000, hi = 0;
  for (int i = 0; i < n; i++) {
    if (pts[2 * i + 1] < lo) lo = pts[2 * i + 1];
    if (pts[2 * i + 1] > hi) hi = pts[2 * i + 1];
  }
  *first = lo * h / 1000 - 1;
  if (*first < 0) *first = 0;
  *last = hi * h / 1000 + 1;
  if (*last > h - 1) *last = h - 1;
}

// The segments' shapes: the 7-Segment font's (segments.h, with their bars snapped to whole
// pixels: snap_poly), or the Modern styles' (segments_dseg.h, drawn as they are).
typedef struct {
  const int16_t *const *polys;
  const uint8_t *lens;
  bool snap;
} SegShapes;
static const SegShapes SHAPES_CLASSIC = { SEG_POLYS, SEG_POLY_LEN, true };
static const SegShapes SHAPES_LIGHT = { SEG7_MODERN_LIGHT, SEG7_MODERN_LIGHT_LEN, false };
static const SegShapes SHAPES_BOLD = { SEG7_MODERN_BOLD, SEG7_MODERN_BOLD_LEN, false };
static const SegShapes SHAPES_CLASSIC_BOLD = { SEG7_CLASSIC_BOLD, SEG7_CLASSIC_BOLD_LEN, false };

// How a segment is filled: solid, as a grid of 2x2 px dots 3 px apart, or as a 2 px outline.
enum { FILL_SOLID, FILL_DOTS, FILL_HOLLOW };

// What draw_digit draws, set for each area of the LCD by use_digits().
static const SegShapes *s_shapes = &SHAPES_CLASSIC;
static int s_fill = FILL_SOLID;
static bool s_matrix;  // dot-matrix digits instead of segments

// A dotted or hollow shape is first drawn into this mask (the biggest is a time digit's segment).
#define MASK_W 48
#define MASK_H 80
static uint8_t s_mask[MASK_H][MASK_W];

// Fills a polygon given in 0..1000 coordinates (snapped: up to 8 points), scaled into the box
// (x, y, w, h), in the current fill (s_fill). A pixel is inside when its centre is (even-odd rule).
static void fill_poly(int x, int y, int w, int h, const int16_t *pts, int n, GColor c, bool dither) {
  int16_t snapped[16];
  if (s_shapes->snap && n <= 8) {
    snap_poly(w, h, pts, n, snapped);
    pts = snapped;
  }
  int first, last;
  poly_rows(pts, n, h, &first, &last);
  const bool masked = s_fill != FILL_SOLID && h <= MASK_H;
  if (masked) memset(s_mask, 0, sizeof(s_mask));
  for (int r = first; r <= last; r++) {
    int32_t yn = (int32_t)(2 * r + 1) * 1000 / (2 * h);
    int32_t xs[8];
    int count = 0;
    for (int i = 0; i < n && count < 8; i++) {
      int32_t x0 = pts[2 * i], y0 = pts[2 * i + 1];
      int32_t x1 = pts[2 * ((i + 1) % n)], y1 = pts[2 * ((i + 1) % n) + 1];
      if ((y0 <= yn) != (y1 <= yn)) xs[count++] = x0 + (x1 - x0) * (yn - y0) / (y1 - y0);
    }
    for (int i = 1; i < count; i++) {
      for (int j = i; j > 0 && xs[j - 1] > xs[j]; j--) {
        int32_t tmp = xs[j]; xs[j] = xs[j - 1]; xs[j - 1] = tmp;
      }
    }
    for (int i = 0; i + 1 < count; i += 2) {
      int c0 = -floor_div(1000 - 2 * xs[i] * w, 2000);   // ceil(px - 0.5)
      int c1 = floor_div(2 * xs[i + 1] * w - 1000, 2000);
      if (c0 > c1) continue;
      if (!masked) {
        span(y + r, x + c0, x + c1, c, dither);
        continue;
      }
      for (int k = c0 < 0 ? 0 : c0; k <= c1 && k < MASK_W; k++) s_mask[r][k] = 1;
    }
  }
  if (!masked) return;
  // Dotted: the pixels on a 3 px grid's 2x2 dots. Hollow: the pixels within 2 px of the edge.
  // Ghosts (dither) are thinned out as usual; dotted ones more, or they look as dense as lit dots.
#define IN(rr, kk) ((rr) >= 0 && (rr) < MASK_H && (kk) >= 0 && (kk) < MASK_W && s_mask[rr][kk])
  for (int r = first; r <= last; r++) {
    for (int k = 0; k < MASK_W; k++) {
      if (!s_mask[r][k]) continue;
      const int px = x + k, py = y + r;
      bool keep = s_fill == FILL_DOTS ? (px % 3 < 2 && py % 3 < 2)
                                      : !(IN(r - 2, k) && IN(r + 2, k) && IN(r, k - 2) && IN(r, k + 2));
      if (keep && dither) {
        keep = BAYER4[py & 3][px & 3] < (s_fill == FILL_DOTS ? s_ghost_density / 3 + 1 : s_ghost_density);
      }
      if (keep) span(py, px, px, c, false);
    }
  }
#undef IN
}

// `wa` thirds of colour a mixed with the rest of colour b (the display has 4 levels per
// channel). With black on white, wa = 1 gives light gray and wa = 2 gives dark gray.
static GColor mix_color(GColor a, GColor b, int wa) {
  GColor c = GColorBlack;
  c.r = (a.r * wa + b.r * (3 - wa) + 1) / 3;
  c.g = (a.g * wa + b.g * (3 - wa) + 1) / 3;
  c.b = (a.b * wa + b.b * (3 - wa) + 1) / 3;
  return c;
}

// A 7-segment digit built from the segment outlines of the "7-Segment" font by
// Jan Bobrowski (see segments.h), scaled to the box. Only the
// segments in `present` are drawn; unlit ones appear as ghosts (if enabled),
// drawn first so lit segments always win.
static void draw_segments(int x, int y, int w, int h, uint8_t on, uint8_t present, GColor ink) {
  for (int pass = s_settings.ghosts ? 0 : 1; pass <= 1; pass++) {
    uint8_t mask = present & (pass ? on : (uint8_t)~on);
    for (int i = 0; i < 7; i++) {
      if (!(mask & (1 << i))) continue;
      fill_poly(x, y, w, h, s_shapes->polys[i], s_shapes->lens[i], pass ? ink : s_ghost, !pass);
    }
  }
}

static void draw_matrix_digit(int x, int y, int w, int h, int value, GColor ink, bool ghosts);

// A digit (or DIGIT_MINUS, or DIGIT_BLANK) in the box, in segments or dot matrix (use_digits).
static void draw_digit(int x, int y, int w, int h, int value, GColor ink) {
  if (s_matrix) {
    draw_matrix_digit(x, y, w, h, value, ink, true);
    return;
  }
  uint8_t on = (value >= 0 && value <= DIGIT_MINUS) ? DIGIT_SEGS[value] : 0;
  draw_segments(x, y, w, h, on, 0x7F, ink);
}

// ---------------------------------------------------------------------------
// Dot-matrix glyphs ('#' = lit)

// Day-of-week letters: 5x5, matching the W-221H's dot-matrix day display.
static const char *day_glyph(char ch) {
  switch (ch) {
    case 'A': return ".###.#...#######...##...#";  // .###. #...# ##### #...# #...#
    case 'D': return "####.#...##...##...#####.";  // ####. #...# #...# #...# ####.
    case 'E': return "######....####.#....#####";  // ##### #.... ####. #.... #####
    case 'F': return "######....####.#....#....";  // ##### #.... ####. #.... #....
    case 'H': return "#...##...#######...##...#";  // #...# #...# ##### #...# #...#
    case 'I': return ".###...#....#....#...###.";  // .###. ..#.. ..#.. ..#.. .###.
    case 'M': return "#...###.###.#.##...##...#";  // #...# ##.## #.#.# #...# #...#
    case 'N': return "#...###..##.#.##..###...#";  // #...# ##..# #.#.# #..## #...#
    case 'O': return ".###.#...##...##...#.###.";  // .###. #...# #...# #...# .###.
    case 'R': return "####.#...#####.#..#.#...#";  // ####. #...# ####. #..#. #...#
    case 'S': return ".#####.....###.....#####.";  // .#### #.... .###. ....# ####.
    case 'T': return "#####..#....#....#....#..";  // ##### ..#.. ..#.. ..#.. ..#..
    case 'U': return "#...##...##...##...#.###.";  // #...# #...# #...# #...# .###.
    case 'W': return "#...##...##.#.###.###...#";  // #...# #...# #.#.# ##.## #...#
    default:  return NULL;
  }
}

// Draws a grid of `cols` x `rows` dots. With `on` false, the '#' dots are drawn
// as ghosts instead (an unlit fixed LCD symbol).
static void draw_dots(int x, int y, const char *bits, int cols, int rows, int pitch, int dot, bool on,
                      GColor ink) {
  if (!bits || (!on && !s_settings.ghosts)) return;
  for (int r = 0; r < rows; r++) {
    for (int c = 0; c < cols; c++) {
      if (bits[r * cols + c] != '#') continue;
      fill(x + c * pitch, y + r * pitch, dot, dot, on ? ink : s_ghost, !on);
    }
  }
}

// Dot-matrix cell: lit dots solid, the rest as ghosts (if enabled). Dots are
// dot_w x dot_h rectangles on a px x py grid.
// A lit dot; with s_solid_digits, a solid block: as wide and tall as its spacing (the last column and
// row as the dots), so the digit is bold but ends where its dots would.
static bool s_solid_digits;  // while drawing the bottom row: dot-matrix digits in solid blocks
static void fill_lit_dot(int x, int y, int cols, int rows, int c, int r, int px, int py, int dot_w, int dot_h,
                         GColor ink) {
  const bool solid = s_solid_digits;
  fill(x + c * px, y + r * py, solid && c + 1 < cols ? px : dot_w, solid && r + 1 < rows ? py : dot_h, ink, false);
}
static void draw_matrix(int x, int y, const char *bits, int cols, int rows, int px, int py, int dot_w,
                        int dot_h, GColor ink) {
  for (int r = 0; r < rows; r++) {
    for (int c = 0; c < cols; c++) {
      bool lit = bits && bits[r * cols + c] == '#';
      if (!lit && !s_settings.ghosts) continue;
      if (lit) fill_lit_dot(x, y, cols, rows, c, r, px, py, dot_w, dot_h, ink);
      else fill(x + c * px, y + r * py, dot_w, dot_h, s_ghost, true);
    }
  }
}

// Day-of-week text: 5x5 letters with 3x5 dots on a 4x6 grid, 22px apart, leaving room for the
// day of the month after them.
static void draw_day(int x, int y, const char *text, GColor ink) {
  for (int i = 0; text[i]; i++) draw_matrix(x + i * 22, y, day_glyph(text[i]), 5, 5, 4, 6, 3, 5, ink);
}

// The "Dot matrix" digit style: 5x7 digits (the classic dot-matrix display's) for the numbers,
// 5x5 ones beside the weekday, and tiny 3x5 letters for the indicator labels.
static const char *const MATRIX_DIGITS[] = {  // 0-9, then the minus
  ".###.#...##...##...##...##...#.###.", "..#...##....#....#....#....#...###.",
  ".###.#...#....#...#...#...#...#####", ".###.#...#....#..##.....##...#.###.",
  "...#...##..#.#.#..#.#####...#....#.", "######....####.....#....##...#.###.",
  "..##..#...#....####.#...##...#.###.", "#####....#...#...#...#....#....#...",
  ".###.#...##...#.###.#...##...#.###.", ".###.#...##...#.####....#...#..##..",
  "...............#####...............",
};
static const char *const MATRIX_DIGITS_5X5[] = {
  ".###.#...##...##...#.###.", "..#...##....#....#...###.", "####.....#.###.#....#####",
  "####.....#.###.....#####.", "#...##...######....#....#", "######....####.....#####.",
  ".###.#....####.#...#.###.", "#####....#...#...#...#...", ".###.#...#.###.#...#.###.",
  ".###.#...#.####....#.###.",
};
// "Blocky dot matrix": the same dots, in bold blocky 5x7 digits (strokes two dots wide), as in
// the digitalcuff face's Bold clock.
static const char *const BLOCKY_DIGITS[] = {  // 0-9, then the minus
  "#######.####.####.####.####.#######", "..##..###...##...##...##...##..####",
  "#####...##...#########...##...#####", "#####...##...##.####...##...#######",
  "##.####.####.#######...##...##...##", "#######...##...#####...##...#######",
  "#######...##...#######.####.#######", "#####...##...##..##...##..##...##..",
  "#######.####.#########.####.#######", "#######.####.#######...##...#######",
  "...............#####...............",
};
_Static_assert(sizeof(".###.#...##...##...##...##...#.###.") == 36, "5x7 glyphs are 35 dots");
static const char *const *s_matrix_digits = MATRIX_DIGITS;  // the 5x7 digits in use (see use_digits)
static bool s_blocky;  // Blocky dot matrix: its 1 is as wide as the other digits

// A 5x7 digit filling the box (dots about two thirds of their spacing wide, nearly as tall as it);
// unlit dots as ghosts unless `ghosts` is false.
static void draw_matrix_digit(int x, int y, int w, int h, int value, GColor ink, bool ghosts) {
  const char *bits = (value >= 0 && value <= DIGIT_MINUS) ? s_matrix_digits[value] : NULL;
  const int px = w / 5, py = h / 7;
  // (Blocky digits too small for gaps between their dots, 3 px or less apart: solid blocks. The
  // bottom row's are solid too: s_solid_digits.)
  const bool solid = s_blocky && px <= 3;
  if (s_blocky && !solid) {  // finer: each of the 5x7 cells as 2x2 dots (a 10x14 grid filling the box)
    for (int j = 0; j < 14; j++) {
      const int y0 = y + j * h / 14, y1 = y + (j + 1) * h / 14 - 1;
      for (int i = 0; i < 10; i++) {
        const int x0 = x + i * w / 10, x1 = x + (i + 1) * w / 10 - 1;
        const bool lit = bits && bits[j / 2 * 5 + i / 2] == '#';
        if (!lit && !(ghosts && s_settings.ghosts)) continue;
        fill(x0, y0, x1 - x0, y1 - y0, lit ? ink : s_ghost, !lit);
      }
    }
    return;
  }
  const int dw = solid ? px : px - (px >= 6 ? 2 : 1), dh = solid ? py : py - (py >= 8 ? 2 : 1);
  x += (w - (5 * px - (px - dw))) / 2;
  y += (h - (7 * py - (py - dh))) / 2;
  if (ghosts) {
    draw_matrix(x, y, bits, 5, 7, px, py, dw, dh, ink);
    return;
  }
  for (int i = 0; bits && i < 35; i++) {
    if (bits[i] == '#') fill_lit_dot(x, y, 5, 7, i % 5, i / 5, px, py, dw, dh, ink);
  }
}

// The LCD's areas, which may use different digits.
typedef enum { AREA_TIME, AREA_DAY, AREA_OTHER } DigitArea;

// The "Modern row": the weekday in 14-segment letters and the day of the month in Modern digits
// (Hollow segments uses Modern Bold's).
static bool modern_row(void) {
  const int st = digit_style();
  return st == DIGITS_MODERN_LIGHT || st == DIGITS_MODERN_BOLD || st == DIGITS_HOLLOW;
}
// Dot-matrix weekday letters and day of the month (5x5).
static bool matrix_row(void) {
  const int st = digit_style();
  return st == DIGITS_MATRIX || st == DIGITS_MATRIX_DOTTED || st == DIGITS_DOTTED || st == DIGITS_BLOCKY;
}

// Sets what draw_digit draws in an area, by digit style.
static void use_digits(DigitArea area) {
  const int st = digit_style();
  s_matrix = st == DIGITS_MATRIX || st == DIGITS_BLOCKY || (st == DIGITS_MATRIX_DOTTED && area != AREA_TIME);
  s_blocky = st == DIGITS_BLOCKY;
  s_matrix_digits = s_blocky ? BLOCKY_DIGITS : MATRIX_DIGITS;
  s_shapes = st == DIGITS_MODERN_LIGHT ? &SHAPES_LIGHT
      : (st == DIGITS_MODERN_BOLD || (st == DIGITS_HOLLOW && area == AREA_DAY)) ? &SHAPES_BOLD : &SHAPES_CLASSIC;
  s_fill = (st == DIGITS_DOTTED || (st == DIGITS_MATRIX_DOTTED && area == AREA_TIME)) ? FILL_DOTS
      : (st == DIGITS_HOLLOW && area != AREA_DAY) ? FILL_HOLLOW : FILL_SOLID;
  // Classic Bold: the day of the month beside the weekday is too small for its wide bars.
  if (st == DIGITS_CLASSIC_BOLD && area != AREA_DAY) s_shapes = &SHAPES_CLASSIC_BOLD;
}

// 14-segment capitals (the Modern row's weekday), each `w` x `h`, `pitch` px apart; no ghosts.
static void draw_seg14_text(int x, int y, int w, int h, int pitch, const char *text, GColor ink) {
  const bool light = digit_style() == DIGITS_MODERN_LIGHT;
  const int16_t *const *polys = light ? SEG14_MODERN_LIGHT : SEG14_MODERN_BOLD;
  const uint8_t *lens = light ? SEG14_MODERN_LIGHT_LEN : SEG14_MODERN_BOLD_LEN;
  const uint16_t *letters = light ? SEG14_MODERN_LIGHT_LETTERS : SEG14_MODERN_BOLD_LETTERS;
  for (; *text; text++, x += pitch) {
    if (*text < 'A' || *text > 'Z') continue;
    for (int k = 0; k < 14; k++) {
      if (letters[*text - 'A'] & (1 << k)) fill_poly(x, y, w, h, polys[k], lens[k], ink, false);
    }
  }
}

// A narrow "1" (3x7) or minus (3 dots) in a sign slot, level with draw_matrix_digit's dots for a
// box `h` tall, `px` px apart.
static void draw_matrix_sign(int x, int y, int h, bool one, int px, GColor ink) {
  static const char ONE[] = ".#.##..#..#..#..#.###";
  const int py = h / 7, dh = py - (py >= 8 ? 2 : 1), dw = px - 1;
  y += (h - (7 * py - (py - dh))) / 2;
  if (one) draw_matrix(x, y, ONE, 3, 7, px, py, dw, dh, ink);
  else draw_matrix(x, y + 3 * py, "###", 3, 1, px, py, dw, dh, ink);
}

// ---------------------------------------------------------------------------
// Fonts for the other digit styles: pre-rendered glyphs (tools/gen_fonts.py, resources/fonts)

// The font file's groups, one per screen area (the order of GROUPS in tools/gen_fonts.py).
typedef enum { FG_TIME, FG_WEEKDAY, FG_DATE, FG_RANGE, FG_LABEL, FG_COUNT } FontGroup;
enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };

static uint8_t *s_font;  // the selected font's file, or NULL for the 7-segment digits

static bool font_active(void) { return s_font != NULL; }

static int le16(const uint8_t *p) { return p[0] | p[1] << 8; }

// A font file's glyph height in group `g`.
static int group_height(const uint8_t *f, int g) { return f[4 + 4 * g]; }

// A glyph's table entry: char, width, advance, left bearing (signed), bitmap offset (2 bytes).
static const uint8_t *find_glyph(const uint8_t *f, int g, char ch) {
  const int count = f[4 + 4 * g + 1];
  const uint8_t *table = f + le16(f + 4 + 4 * g + 2);
  for (int i = 0; i < count; i++) {
    if (table[6 * i] == (uint8_t)ch) return table + 6 * i;
  }
  return NULL;
}

static int font_height(FontGroup g) { return group_height(s_font, g); }
static const uint8_t *font_glyph(FontGroup g, char ch) { return find_glyph(s_font, g, ch); }

// Checks a font file before it is used: its header (`groups` groups), and that every table and
// bitmap is inside it.
static bool font_valid(const uint8_t *f, size_t size, int groups) {
  if (size < 4 + 4 * (size_t)groups || f[0] != 'L' || f[1] != 'F' || f[2] != 1 || f[3] != groups) return false;
  for (int g = 0; g < groups; g++) {
    const size_t h = f[4 + 4 * g], count = f[4 + 4 * g + 1], table = le16(f + 4 + 4 * g + 2);
    if (table + 6 * count > size) return false;
    for (size_t i = 0; i < count; i++) {
      const uint8_t *e = f + table + 6 * i;
      if ((size_t)le16(e + 4) + h * ((e[1] * 2 + 7) / 8) > size) return false;
    }
  }
  return true;
}

// A font file from the resources, in memory, or NULL if it can't be loaded.
static uint8_t *load_font(uint32_t id, int groups) {
  ResHandle handle = resource_get_handle(id);
  const size_t size = resource_size(handle);
  uint8_t *buf = malloc(size);
  if (!buf) return NULL;
  if (resource_load(handle, buf, size) != size || !font_valid(buf, size, groups)) {
    free(buf);
    return NULL;
  }
  return buf;
}

// Loads the font of the chosen digit style (only that one is in memory), or none for the
// 7-segment digits. If it can't be loaded, the face falls back to the 7-segment digits.
static int s_font_style = -1;  // the digit style s_font was loaded for
static void load_digit_font(void) {
  if (s_font) {
    free(s_font);
    s_font = NULL;
  }
  s_font_style = digit_style();
  uint32_t id;
  switch (s_font_style) {
    case DIGITS_ICEBERG: id = RESOURCE_ID_FONT_ICEBERG; break;
    case DIGITS_BEBAS: id = RESOURCE_ID_FONT_BEBAS; break;
    case DIGITS_QUANTICO: id = RESOURCE_ID_FONT_QUANTICO; break;
    case DIGITS_TEKO: id = RESOURCE_ID_FONT_TEKO; break;
    case DIGITS_ORBITRON: id = RESOURCE_ID_FONT_ORBITRON; break;
    case DIGITS_SQUADA: id = RESOURCE_ID_FONT_SQUADA; break;
    default: return;
  }
  s_font = load_font(id, FG_COUNT);
}

// Copies a glyph of font `f` with its top-left corner at (x, y). Coverage 3 is the ink and 1-2
// are shades between the ink and the background `bg`. With `density` below DENSITY_FULL only the
// solid part is drawn, as dots (inactive indicator labels).
static void blit_glyph(const uint8_t *f, int g, const uint8_t *e, int x, int y, GColor ink, GColor bg,
                       int density) {
  const int w = e[1], h = group_height(f, g), stride = (w * 2 + 7) / 8;
  const uint8_t *bits = f + le16(e + 4);
  const uint8_t shade[4] = { 0, mix_color(ink, bg, 1).argb, mix_color(ink, bg, 2).argb, ink.argb };
  for (int r = 0; r < h; r++) {
    const int yy = y + r;
    if (yy < 0 || yy >= PBL_DISPLAY_HEIGHT) continue;
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, yy);
    for (int c = 0; c < w; c++) {
      const int xx = x + c;
      if (xx < row.min_x || xx > row.max_x) continue;
      const int level = (bits[r * stride + (c >> 2)] >> (6 - 2 * (c & 3))) & 3;
      if (level == 0) continue;
      if (density >= DENSITY_FULL) row.data[xx] = shade[level];
      else if (level >= 2 && BAYER4[yy & 3][xx & 3] < density) row.data[xx] = ink.argb;
    }
  }
}

// What the fonts' edges are mixed with: the LCD, or a lit pill's colour while its label is drawn.
static GColor s_text_bg;

// A digit-style glyph on the LCD.
static void draw_glyph(FontGroup g, const uint8_t *e, int x, int y, GColor ink, int density) {
  blit_glyph(s_font, g, e, x, y, ink, s_text_bg.argb ? s_text_bg : s_lcd, density);
}

// The width of a text (the sum of its advances); a space is as wide as a '0' (a blank digit).
static int font_text_width(FontGroup g, const char *text) {
  int w = 0;
  for (const char *p = text; *p; p++) {
    const uint8_t *e = font_glyph(g, *p == ' ' ? '0' : *p);
    if (e) w += e[2];
  }
  return w;
}

// Draws a text in the box x..x+w-1, on the baseline `baseline`.
static void font_draw_text(FontGroup g, const char *text, int x, int w, int baseline, int align,
                           GColor ink, int density) {
  if (align != ALIGN_LEFT) {
    const int tw = font_text_width(g, text);
    x += align == ALIGN_RIGHT ? w - tw : (w - tw) / 2;
  }
  const int top = baseline - font_height(g);
  for (const char *p = text; *p; p++) {
    const uint8_t *e = font_glyph(g, *p == ' ' ? '0' : *p);
    if (!e) continue;
    if (*p != ' ') draw_glyph(g, e, x + (int8_t)e[3], top, ink, density);
    x += e[2];
  }
}

// One glyph whose ink is centred on cx (the time's digits, each in its own box).
static void font_draw_centered(FontGroup g, char ch, int cx, int baseline, GColor ink) {
  const uint8_t *e = font_glyph(g, ch);
  if (e) draw_glyph(g, e, cx - e[1] / 2, baseline - font_height(g), ink, DENSITY_FULL);
}

// The bezels' font (Chakra Petch, pre-rendered by tools/gen_fonts.py into bezel.bin): every
// character an upper-cased custom text may use, with capitals 13 px tall, and 11 px for texts
// too long for 13. A glyph's bitmap starts at the top of the capitals and reaches below the
// baseline. A text with any other character (an emoji, an accent) uses the system font.
// (BG_TINY: digits only; BG_LABEL: the indicator labels' characters.)
typedef enum { BG_NORMAL, BG_SMALL, BG_TINY, BG_LABEL, BG_COUNT } BezelGroup;
static const uint8_t BEZEL_CAP[BG_COUNT] = { 13, 11, 9, 10 };
static uint8_t *s_bezel_font;  // NULL if it couldn't be loaded: the system font is used instead

static bool bezel_font_has(BezelGroup g, const char *text) {
  if (!s_bezel_font) return false;
  for (const char *p = text; *p; p++) {
    if (!find_glyph(s_bezel_font, g, *p)) return false;
  }
  return true;
}

static int bezel_text_width(BezelGroup g, const char *text) {
  int w = 0;
  for (const char *p = text; *p; p++) w += find_glyph(s_bezel_font, g, *p)[2];
  return w;
}

// A text's width to the right of its last glyph's ink (its advance, less the last glyph's spacing).
static int bezel_ink_width(BezelGroup g, const char *text) {
  int w = 0, ink = 0;
  for (const char *p = text; *p; p++) {
    const uint8_t *e = find_glyph(s_bezel_font, g, *p);
    ink = w + (int8_t)e[3] + e[1];
    w += e[2];
  }
  return ink;
}

// Draws a text with the top of its capitals at `cap_top`, on the case colour.
static void bezel_draw_text_on(BezelGroup g, const char *text, int x, int cap_top, GColor ink, GColor bg,
                               int density) {
  for (const char *p = text; *p; p++) {
    const uint8_t *e = find_glyph(s_bezel_font, g, *p);
    blit_glyph(s_bezel_font, g, e, x + (int8_t)e[3], cap_top, ink, bg, density);
    x += e[2];
  }
}
static void bezel_draw_text(BezelGroup g, const char *text, int x, int cap_top, GColor ink) {
  bezel_draw_text_on(g, text, x, cap_top, ink, s_col[COL_CASE], DENSITY_FULL);
}

// ---------------------------------------------------------------------------
// Data helpers

static bool weather_valid(void) {
  return s_weather.updated != 0 && time(NULL) - s_weather.updated <= WEATHER_MAX_AGE;
}

// Today's high and low: from a valid reading taken on the current day (they belong to the day
// they were fetched for, so they turn to "--" at midnight until the next reading).
static bool range_valid(void) {
  if (!weather_valid() || !s_weather.has_range) return false;
  const time_t updated = s_weather.updated;
  return localtime(&updated)->tm_yday == s_now.tm_yday;
}

static void update_heart_rate(void) {
#if defined(PBL_HEALTH)
  time_t now = time(NULL);
  HealthServiceAccessibilityMask mask =
      health_service_metric_accessible(HealthMetricHeartRateBPM, now, now);
  HealthValue bpm = (mask & HealthServiceAccessibilityMaskAvailable)
      ? health_service_peek_current_value(HealthMetricHeartRateBPM) : 0;
  s_hr = bpm > 0 ? (int)bpm : -1;
#endif
}

static void update_steps(void) {
#if defined(PBL_HEALTH)
  time_t start = time_start_of_today();
  time_t end = time(NULL);
  HealthServiceAccessibilityMask mask =
      health_service_metric_accessible(HealthMetricStepCount, start, end);
  s_steps = (mask & HealthServiceAccessibilityMaskAvailable)
      ? (int)health_service_sum_today(HealthMetricStepCount) : -1;
#endif
}

// True for colours a "light on dark" treatment suits (the ghosts are fainter on those).
static bool is_dark(GColor c) { return 299 * c.r + 587 * c.g + 114 * c.b < 1500; }
// Darker than dark gray: a lit pill's label is white on it (black on anything lighter).
static bool pill_is_dark(GColor c) { return 299 * c.r + 587 * c.g + 114 * c.b < 1000; }

// Whether the sun is down at `now` (*night), from the last sunrise or sunset before it among the
// ones the phone sent (each moved back a day at a time until it is before `now`, as they move only
// minutes a day). False while none came yet.
static bool sun_is_down(time_t now, bool *night) {
  time_t best = 0;
  for (int i = 0; i < 4; i++) {
    time_t t = s_weather.sun[i];
    if (t <= 0) continue;
    if (t > now) t -= ((t - now) / 86400 + 1) * 86400;
    if (!best || t > best) {
      best = t;
      *night = i % 2 == 1;  // the last one was a sunset
    }
  }
  return best != 0;
}

// Night mode: on (and the sunrise and sunset known) from sunset to sunrise.
static bool night_now(void) {
  bool night = false;
  return s_settings.night_mode && sun_is_down(time(NULL), &night) && night;
}

// The night colours: black on a white LCD (the unlit segments white too, so not shown) in a light
// gray case, with red minutes and heart, and dark gray lines and window edge.
static void use_night_colors(void) {
  for (int i = 0; i < COL_COUNT; i++) s_col[i] = GColorBlack;
  s_col[COL_CASE] = GColorLightGray;
  s_col[COL_LCD] = GColorWhite;
  s_col[COL_MINUTES] = GColorFromHEX(0xFF0000);
  s_col[COL_UNLIT] = GColorWhite;  // no unlit segments or faint labels at night
  s_col[COL_BADGE] = GColorFromHEX(0xFF0000);
  s_col[COL_EDGE] = s_col[COL_RULES] = GColorDarkGray;
  s_col[COL_PANEL] = GColorLightGray;
}

static void apply_theme(void) {
  bool inv = s_settings.inverted;
  s_night = night_now();
  // The digit style's font (night mode may draw another style): loaded when the style changes.
  if (digit_style() != s_font_style) load_digit_font();

  // One colour per component: the custom ones, or else the normal or inverted LCD. The case is
  // black, silver or a colour of its own either way (Case color).
  const GColor frame = s_settings.case_custom ? (GColor){ .argb = s_settings.case_argb | 0xC0 }
      : s_settings.silver ? GColorLightGray : GColorBlack;
  if (s_colors.enabled) {
    for (int i = 0; i < COL_COUNT; i++) s_col[i] = (GColor){ .argb = s_colors.argb[i] | 0xC0 };
    s_col[COL_CASE] = frame;
  } else {
    const GColor ink = inv ? GColorWhite : GColorBlack;
    // The case does not depend on the theme; its text is black or white, whichever reads on it.
    const GColor frame_text = is_dark(frame) ? GColorWhite : GColorBlack;
    for (int i = 0; i < COL_COUNT; i++) s_col[i] = ink;
    s_col[COL_CASE] = frame;
    s_col[COL_BADGE] = frame_text;
    s_col[COL_HEART] = s_col[COL_LABEL] = s_col[COL_BT] = s_col[COL_PM] = frame_text;
    s_col[COL_EDGE] = GColorBlack;
    s_col[COL_LCD] = inv ? GColorBlack : GColorWhite;
    s_col[COL_UNLIT] = s_col[COL_PANEL] = inv ? GColorDarkGray : GColorLightGray;
    // The weather panel's numbers: the LCD's ink, or on the case colour (part of the bottom bar)
    // the case's text colour.
    s_col[COL_TOP_RIGHT] = s_settings.weather_panel == 3 ? frame_text : ink;  // (3: PANEL_BAR)
  }
  if (s_night) use_night_colors();  // instead of all of the above
  s_lcd = s_col[COL_LCD];
  s_ghost = s_col[COL_UNLIT];

  // Light dots on a dark LCD look brighter than dark dots on a light one, so the unlit
  // segments are sparser there. Inactive indicator labels are solid on a light LCD, dotted on
  // a dark one (dark gray is the darkest shade there is, so dots make it dimmer).
  const bool dark = is_dark(s_lcd);
  s_ghost_density = dark ? GHOST_DENSITY_INVERTED : GHOST_DENSITY;
}

static void apply_backlight(void) {
#if defined(PBL_RGB_BACKLIGHT)
  if (s_settings.backlight == BACKLIGHT_SYSTEM) light_set_system_color();
  else if (s_settings.backlight == BACKLIGHT_CUSTOM) light_set_color_rgb888(s_settings.backlight_custom);
  else light_set_color_rgb888(s_settings.backlight);
#endif
}

// ---------------------------------------------------------------------------
// Drawing

// Screen layout (Pebble Time 2, 200x228): a black case with a white "LCD" panel
// running edge to edge, between a top and a bottom bezel of the same height (BEZEL_H rows
// each, outside the LCD window's 2 px edges).
#define LCD_X 0
#define LCD_Y 0
#define LCD_W 200
#define LCD_H 200
#define BEZEL_H 26
_Static_assert(LCD_Y + LCD_H + 2 + BEZEL_H == PBL_DISPLAY_HEIGHT, "the LCD and the bezel don't fill the screen");

// Row 1: weekday and day of the month (left) and the weather (right), in the rows
// BOX_TOP..BOX_BOTTOM (the weather reaching a little lower).
#define WEEKDAY_Y 10
#define BOX_TOP 10      // the row's top (= weekday top)
#define BOX_BOTTOM 38   // and bottom (= weekday bottom)
#define WX_H 34         // the weather's height, from BOX_TOP

// Row 2: the time.
// Proportions measured on the W-221H: the time is ~41% of the LCD height and sits
// just above the rule, and its digits are spread across nearly the whole width: the first digit's box starts about
// 4px from the edge. (The original's PM marker, in the empty left part of that box, is an
// indicator here.)
// With the weather panel in the case colour there is no bottom bar: the rows below the weekday
// move down by the bar's height (BAR_GAIN), and the heart rate, the chance of rain, PM and
// Bluetooth go in a status row on the LCD between the weekday's row and the time.
#define NO_BAR (s_settings.weather_panel == 3)  // (PANEL_BAR)
#define BAR_GAIN (BEZEL_H + 2)
#define TIME_Y (56 + (NO_BAR ? BAR_GAIN + 2 : 0))  // (with no bar, 2 px closer to the panel: the Bluetooth-off row above it keeps 4 px each side)
#define TIME_W 35
#define TIME_H 74
_Static_assert(TIME_H <= MASK_H, "taller digits than the mask are drawn solid, not dotted or hollow");
// The steps column, left of the time (with no bottom bar, the steps are right of it instead: the
// time starts at the weekday's and the heart's left edge).
#define STEPS_W (NO_BAR ? 2 : 15)
#define TIME_RIGHT (STEPS_W + 140 + TIME_W)  // the time's right edge (its last digit box's)

// Row 3: today's low and high (left) and the indicators (right), under a 2px rule.
#define ROW3_LINE_Y (144 + (NO_BAR ? BAR_GAIN : 0))
// The status row's middle (with no bottom bar); the heart at its left, level with the weekday and
// the time, the heart rate after it; the steps scale at the right, its right edge (inclusive) level
// with the status row's last item's.
#define STATUS_MID (BOX_TOP + WX_H + 12)  // (6 px under the weekday row)
#define STATUS_HEART_X 4
#define STATUS_HR_X (STATUS_HEART_X + 17)
#define STEPS_COL_RIGHT (LCD_X + LCD_W - 3)
#define ROW3_DIV_X 155  // vertical divider between the low / high / feels-like box and the indicators' box

// Bezels: the top of the bezel font's capitals at its full size in each bezel, where the icons
// line up.
#define BOTTOM_CAP_Y (PBL_DISPLAY_HEIGHT - BEZEL_H + (BEZEL_H - 13) / 2)

static const char *const DAYS[] = { "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT" };

static void draw_text(GContext *ctx, const char *text, GRect box, GTextAlignment align, GColor color) {
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, text, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD), box,
                     GTextOverflowModeTrailingEllipsis, align, NULL);
}

// A bezel text is drawn in the bezel font when it has all the text's characters, at the size its
// bezel chose (see draw_bottom_bezel), cut with "..." if it still doesn't fit
// its box. Otherwise it is drawn in the system font (Gothic 18 bold), which cuts it the same way.
typedef enum { BAR_TOP, BAR_BOTTOM } Bezel;

// A bezel text in the box x..x+w-1, centred in its bezel's height.
static void draw_bezel_text(GContext *ctx, Bezel bar, BezelGroup g, const char *text, int x, int w,
                            GTextAlignment align, GColor color) {
  if (bezel_font_has(g, text)) {
    char cut[32];
    if (bezel_text_width(g, text) > w) {  // as many characters as fit before "..."
      const int dots = bezel_text_width(g, "...");
      size_t n = 0;
      int tw = 0;
      while (text[n] && n + 4 < sizeof(cut)) {
        const int adv = find_glyph(s_bezel_font, g, text[n])[2];
        if (tw + adv + dots > w) break;
        tw += adv;
        n++;
      }
      while (n > 0 && text[n - 1] == ' ') n--;  // no space before the dots
      memcpy(cut, text, n);
      memcpy(cut + n, "...", 4);
      text = cut;
    }
    const int tw = bezel_text_width(g, text);
    x += align == GTextAlignmentRight ? w - tw : align == GTextAlignmentCenter ? (w - tw) / 2 : 0;
    const int cap_y = (bar == BAR_TOP ? 0 : PBL_DISPLAY_HEIGHT - BEZEL_H) + (BEZEL_H - BEZEL_CAP[g]) / 2;
    if (!(s_fb = graphics_capture_frame_buffer(ctx))) return;
    bezel_draw_text(g, text, x, cap_y, color);
    graphics_release_frame_buffer(ctx, s_fb);
    s_fb = NULL;
    return;
  }
  // The system font's 11 px capitals start 7 px below the box top: centred in the bezel.
  const int top = (bar == BAR_TOP ? 0 : PBL_DISPLAY_HEIGHT - BEZEL_H) + (BEZEL_H - 11) / 2 - 7;
  draw_text(ctx, text, GRect(x, top, w, 22), align, color);
}


// How far the Quiet Time colon line reaches beyond the colon's dots, at each end.
#define QUIET_LINE_EXTRA 3

// The rows of the digit font's colon (from the top of its glyph): the first and last with ink,
// and the empty ones between its two dots (gap0..gap1).
static bool font_colon_rows(int *top, int *bottom, int *gap0, int *gap1) {
  const uint8_t *e = font_glyph(FG_TIME, ':');
  if (!e) return false;
  const int w = e[1], h = font_height(FG_TIME), stride = (w * 2 + 7) / 8;
  const uint8_t *bits = s_font + le16(e + 4);
  *top = *bottom = *gap0 = *gap1 = -1;
  for (int r = 0; r < h; r++) {
    bool ink = false;
    for (int c = 0; c < w && !ink; c++) ink = ((bits[r * stride + c / 4] >> (6 - 2 * (c % 4))) & 3) >= 2;
    if (!ink) continue;
    if (*top >= 0 && r > *bottom + 1 && *gap0 < 0) {
      *gap0 = *bottom + 1;
      *gap1 = r - 1;
    }
    if (*top < 0) *top = r;
    *bottom = r;
  }
  return *top >= 0;
}

// The digit font's colon as a line (Quiet Time): as wide as the colon's dots, from a little above
// the first to a little below the second.
static void draw_font_colon_line(int cx, int baseline) {
  const uint8_t *e = font_glyph(FG_TIME, ':');
  int top, bottom, gap0, gap1;
  if (!e || !font_colon_rows(&top, &bottom, &gap0, &gap1)) return;
  const int w = e[1], h = font_height(FG_TIME);
  const int y0 = baseline - h + top - QUIET_LINE_EXTRA, y1 = baseline - h + bottom + 1 + QUIET_LINE_EXTRA;
  fill(cx - w / 2, y0, w, y1 - y0, s_col[COL_COLON], false);
}

static bool is_24h(void) {
  if (s_settings.time_format == FORMAT_AUTO) return clock_is_24h_style();
  return s_settings.time_format == FORMAT_24H;
}

// Imperial measurement system (chosen on the watch) means Fahrenheit when following it.
static bool use_fahrenheit(void) {
  if (s_settings.temp_unit != UNIT_AUTO) return s_settings.temp_unit == UNIT_F;
#if defined(PBL_HEALTH)
  return health_service_get_measurement_system_for_display(HealthMetricWalkedDistanceMeters) ==
         MeasurementSystemImperial;
#else
  return false;
#endif
}

// A temperature in tenths of a degree Celsius, in the unit shown, rounded.
static int display_temp(int t10) {
  if (use_fahrenheit()) {
    int f50 = t10 * 9 + 1600;  // fiftieths of a degree Fahrenheit, rounded only once below
    return (f50 + (f50 >= 0 ? 25 : -25)) / 50;
  }
  return (t10 + (t10 >= 0 ? 5 : -5)) / 10;
}

// The big time.
// A text in the bezel font standing on its side, reading upwards: its capitals' tops face left,
// at column x, and it starts at row y (its first letter's left edge) and runs up.
static void bezel_draw_text_up(BezelGroup g, const char *text, int x, int y, GColor ink) {
  for (const char *p = text; *p; p++) {
    const uint8_t *e = find_glyph(s_bezel_font, g, *p);
    const int w = e[1], h = group_height(s_bezel_font, g), stride = (w * 2 + 7) / 8;
    const uint8_t *bits = s_bezel_font + le16(e + 4);
    const uint8_t shade[4] = { 0, mix_color(ink, s_lcd, 1).argb, mix_color(ink, s_lcd, 2).argb, ink.argb };
    const int y0 = y - (int8_t)e[3];
    for (int r = 0; r < h; r++) {
      for (int c = 0; c < w; c++) {
        const int level = (bits[r * stride + (c >> 2)] >> (6 - 2 * (c & 3))) & 3;
        const int xx = x + r, yy = y0 - c;
        if (!level || yy < 0 || yy >= PBL_DISPLAY_HEIGHT) continue;
        GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, yy);
        if (xx >= row.min_x && xx <= row.max_x) row.data[xx] = shade[level];
      }
    }
    y -= e[2];
  }
}

// The step count: 5.2K, 12K.
static void steps_text(char *text, size_t n) {
  if (s_steps >= 10000) snprintf(text, n, "%dK", s_steps / 1000);
  else if (s_steps >= 1000) snprintf(text, n, "%d.%dK", s_steps / 1000, s_steps % 1000 / 100);
  else if (s_steps >= 0) snprintf(text, n, "%d", s_steps);
  else snprintf(text, n, "--");
}

// The top-left corner: the day's step count on its side, reading up, as tall as the top row; the
// weekday comes after it. Under it, down the left of the time, a narrow scale filling up towards
// the day's goal (a tick every tenth, longer at half and at the goal).
#define STEPS_GOAL_DEFAULT 10000
static int weekday_x(void) { return NO_BAR ? 4 : 2 + BEZEL_CAP[BG_SMALL] + 9; }  // (no bar: steps elsewhere)

static int s_temp_ink_bottom = -1, s_temp_ink_top = -1;  // the temperature's ink's bottom row as last drawn, or -1
// The time's top and bottom rows, steady whatever the digits (the steps scale's brackets line up
// with them): measured on digits drawn and wiped in its last place (see draw_lcd).
static int s_time_top = -1, s_time_bottom = -1, s_time_right = -1;  // (s_time_right inclusive)
static void time_rows(int *top, int *bottom) {
  *top = s_time_top >= 0 ? s_time_top : TIME_Y, *bottom = s_time_bottom >= 0 ? s_time_bottom : TIME_Y + TIME_H - 1;
}
static void save_rect(int y0, bool restore);
static bool saved_ink(int y0, int *l, int *t, int *r, int *b);
static bool saved_ink_of(int y0, const GColor *strong, int *l, int *t, int *r, int *b);
static void draw_steps(void) {
  const GColor ink = s_col[COL_WEEKDAY];
  if (NO_BAR) {
    // A scale of ten blocks (a tenth of the goal each, lit from the bottom up) between square brackets
    // (their ends turned in), at the right edge (which the temperature, the battery and its % share),
    // from level with the status row's digits down to level with the time's bottom (time_rows).
    // (The count is in the status row: draw_bottom_bezel.)
    enum { BLOCKS = 10, BLOCK_GAP = 3 };
    const int goal = s_settings.steps_goal ? s_settings.steps_goal : STEPS_GOAL_DEFAULT;
    int top, bottom;
    time_rows(&top, &bottom);
    const int cap = BEZEL_CAP[BG_SMALL], x0 = STEPS_COL_RIGHT + 1 - cap, x1 = x0 + cap - 1;
    // (its top level with the status row's digits' top, if that keeps 4 px under the temperature)
    const int under_temp = (s_temp_ink_bottom > 0 ? s_temp_ink_bottom : BOX_TOP + WX_H - 1) + 5;
    top = STATUS_MID - BEZEL_CAP[BG_NORMAL] / 2;
    if (top < under_temp) top = under_temp;
    fill(x0, top, cap, 2, ink, false);
    fill(x0, top + 2, 2, 3, ink, false);
    fill(x1 - 1, top + 2, 2, 3, ink, false);
    fill(x0, bottom - 1, cap, 2, ink, false);
    fill(x0, bottom - 4, 2, 3, ink, false);
    fill(x1 - 1, bottom - 4, 2, 3, ink, false);
    // The blocks fill the rows between the brackets (3 px from each), 3 px apart, as wide as the
    // room between the brackets' ends (their heights differ by at most 1 px).
    const int st = top + 5, sb = bottom - 4, span = sb - st;  // (rows st to sb - 1)
    const int lit = s_steps <= 0 ? 0 : s_steps >= goal ? BLOCKS : s_steps * BLOCKS / goal;
    for (int k = 0; k < BLOCKS; k++) {  // (k from the top; lit from the bottom)
      const int ya = st + k * (span + BLOCK_GAP) / BLOCKS, yb = st + (k + 1) * (span + BLOCK_GAP) / BLOCKS - BLOCK_GAP;
      const bool on = BLOCKS - 1 - k < lit;
      fill(x0 + 2, ya, cap - 4, yb - ya, on ? ink : s_ghost, !on);
    }
    return;
  } else {
    char text[12];
    steps_text(text, sizeof(text));
    bezel_draw_text_up(BG_SMALL, text, 2, BOX_TOP + (WX_H + bezel_text_width(BG_SMALL, text)) / 2, ink);
  }
  const int goal = s_settings.steps_goal ? s_settings.steps_goal : STEPS_GOAL_DEFAULT;
  const int top = BOX_TOP + WX_H + 6, bottom = TIME_Y + TIME_H - 2, h = bottom - top;
  const int lit = s_steps <= 0 ? 0 : s_steps >= goal ? h : h * s_steps / goal;
  fill(3, top, 3, h - lit, s_ghost, true);
  fill(3, bottom - lit, 3, lit, ink, false);
  for (int k = 0; k <= 10; k++) fill(7, top + h * k / 10, k % 5 ? 2 : 4, 1, k % 5 ? s_ghost : ink, false);
}

static bool glyph_ink(FontGroup g, const uint8_t *e, int *l, int *r);
static void draw_time(void) {
  bool is24 = is_24h();
  int hour = s_now.tm_hour;
  if (!is24) {
    hour %= 12;
    if (hour == 0) hour = 12;
  }
  const int ty = TIME_Y, tw = TIME_W, th = TIME_H;
  // Digit boxes (left edges) and the colon, spread like the original's.
  const int X[4] = { STEPS_W + 2, STEPS_W + 42, STEPS_W + 98, TIME_RIGHT - TIME_W };
  const int colon_x = STEPS_W + 85;
  enum { FONT_TIME_DX = 0 };
  // (PM is on the bottom bezel, beside BT.)
  const bool zero12 = !is24 && s_settings.pm_in_box;
  // 12-hour: the first digit is blank or a 1 (or with the leading zero, 0 or 1). 24-hour: the
  // leading zero is optional.
  int tens = (hour >= 10 || (is24 && !s_settings.hour_no_zero) || zero12) ? hour / 10 : DIGIT_BLANK;
  if (font_active()) {
    // Each digit centred in its box, the group centred on the digits' height; the font's colon
    // is centred on the digits too (tools/gen_fonts.py).
    const int base = ty + (th + font_height(FG_TIME)) / 2;
    const int c0 = X[0] + tw / 2 + FONT_TIME_DX, c1 = X[1] + tw / 2 + FONT_TIME_DX;
    const int c2 = X[2] + tw / 2 + FONT_TIME_DX, c3 = X[3] + tw / 2 + FONT_TIME_DX;
    if (tens != DIGIT_BLANK) font_draw_centered(FG_TIME, '0' + tens, c0, base, s_col[COL_HOURS]);
    font_draw_centered(FG_TIME, '0' + hour % 10, c1, base, s_col[COL_HOURS]);
    // The colon centred between the hour's and the minutes' ink, as drawn.
    int cc = (c1 + c2) / 2;
    const uint8_t *e1 = font_glyph(FG_TIME, '0' + hour % 10), *e2 = font_glyph(FG_TIME, '0' + s_now.tm_min / 10);
    int l1, r1, l2, r2;
    if (e1 && e2 && glyph_ink(FG_TIME, e1, &l1, &r1) && glyph_ink(FG_TIME, e2, &l2, &r2)) {
      cc = (c1 - e1[1] / 2 + r1 + 1 + c2 - e2[1] / 2 + l2) / 2;
    }
    if (s_quiet) draw_font_colon_line(cc, base);
    else font_draw_centered(FG_TIME, ':', cc, base, s_col[COL_COLON]);
    font_draw_centered(FG_TIME, '0' + s_now.tm_min / 10, c2, base, s_col[COL_MINUTES]);
    font_draw_centered(FG_TIME, '0' + s_now.tm_min % 10, c3, base, s_col[COL_MINUTES]);
    return;
  }
  if (is24 || zero12) {
    draw_digit(X[0], ty, tw, th, tens, s_col[COL_HOURS]);
  } else if (s_matrix) {  // just the 1
    draw_matrix_digit(X[0], ty, tw, th, tens, s_col[COL_HOURS], false);
  } else {
    // In 12-hour mode the first digit can only be a 1 (or blank), so it only has
    // the two right-hand segments, as on the real watch.
    draw_segments(X[0], ty, tw, th, tens == 1 ? SEG_B | SEG_C : 0, SEG_B | SEG_C, s_col[COL_HOURS]);
  }
  draw_digit(X[1], ty, tw, th, hour % 10, s_col[COL_HOURS]);
  // As on the original, the colon's dots are centred 36% and 70% of the way down the digits.
  // Dotted digits have a colon of 2x2 dots, hollow ones of hollow squares. During Quiet Time it
  // is a line instead, from a little above the first dot to a little below the second.
  const int dot = 7, dot1 = th * 36 / 100, dot2 = th * 70 / 100;  // dot size; centres below the top
  if (s_quiet) {
    const int y0 = ty + dot1 - dot / 2 - QUIET_LINE_EXTRA, y1 = ty + dot2 - dot / 2 + dot + QUIET_LINE_EXTRA;
    if (s_fill == FILL_DOTS) {
      for (int y = y0 - 1; y + 2 <= y1 + 1; y += 3) {
        for (int i = 0; i < 3; i++) fill(colon_x + i * 3 - 1, y, 2, 2, s_col[COL_COLON], false);
      }
    } else {
      fill(colon_x, y0, dot, y1 - y0, s_col[COL_COLON], false);
      if (s_fill == FILL_HOLLOW) fill(colon_x + 2, y0 + 2, dot - 4, y1 - y0 - 4, s_lcd, false);
    }
  }
  for (int k = 0; k < 2 && !s_quiet; k++) {
    const int cy = ty + (k ? dot2 : dot1) - dot / 2;
    if (s_blocky) {  // (each dot 2x2 of the Blocky digits' fine dots, on their pitch)
      const int pxw = tw / 10, pyh = th / 14, cx = colon_x + (dot - 2 * pxw) / 2, cy2 = cy + (dot - 2 * pyh) / 2;
      for (int i = 0; i < 4; i++) fill(cx + i % 2 * pxw, cy2 + i / 2 * pyh, pxw - 1, pyh - 1, s_col[COL_COLON], false);
    } else if (s_fill == FILL_DOTS) {
      for (int i = 0; i < 9; i++) fill(colon_x + i % 3 * 3 - 1, cy + i / 3 * 3 - 1, 2, 2, s_col[COL_COLON], false);
    } else {
      fill(colon_x, cy, dot, dot, s_col[COL_COLON], false);
      if (s_fill == FILL_HOLLOW) fill(colon_x + 2, cy + 2, dot - 4, dot - 4, s_lcd, false);
    }
  }
  draw_digit(X[2], ty, tw, th, s_now.tm_min / 10, s_col[COL_MINUTES]);
  draw_digit(X[3], ty, tw, th, s_now.tm_min % 10, s_col[COL_MINUTES]);
}

// The weather panel's backgrounds (see draw_weather_panel).
enum { PANEL_PLAIN = 0, PANEL_SHADED = 1, PANEL_DOTS = 2, PANEL_BAR = 3, PANEL_COUNT };
// With the panel in the case colour ("part of the bottom bar"), there is no bottom bar: the panel
// runs down to the screen's bottom, and right of its divider the LCD does too (with the battery
// and Bluetooth).
#define BAR_COL_X (ROW3_DIV_X + 2)
static bool panel_bar(void) { return s_settings.weather_panel == PANEL_BAR; }
// Whether the chance of rain is shown (a pill on the bottom bezel, or in the status row).
static bool rain_shown(void) { return s_settings.show_rain && s_weather.rain > 1 && weather_valid(); }

// The bottom line of something `h` px tall in the bottom row, centred between the divider line
// and the bottom of the LCD (with no bottom bar, of the screen).
static int row3_base(int h) {
  const int top = ROW3_LINE_Y + 2, bottom = panel_bar() ? PBL_DISPLAY_HEIGHT - 1 : LCD_Y + LCD_H - 1;
  return (top + bottom + 1) / 2 + h / 2;
}

// The baseline of the weekday (and the day of the month) in a font: centred on the indicators' row.
static int font_weekday_base(void) {
  return (BOX_TOP + BOX_BOTTOM + font_height(FG_WEEKDAY)) / 2;
}

static int top_temp_start(void);

// The day of the month after the weekday, e.g. "MON 05": wide (bigger digits, further from the
// weekday) when that leaves room for the weather picture before the temperature, else narrower.
// Returns its right edge.
static int month_day(bool draw) {
  const int d = s_now.tm_mday, h = BOX_BOTTOM - BOX_TOP;
  const GColor ink = s_col[COL_WEEKDAY];
  const int room = top_temp_start() - 5 - 26 - 5;  // the latest the date may end (the picture 5 px clear)
  const int dx = weekday_x() - 6;  // (the positions below are for a weekday starting at 6)
  if (font_active()) {  // the date font (a size bigger), or the weekday's
    char text[3] = { '0' + d / 10, '0' + d % 10, 0 };
    const int x0 = weekday_x() + font_text_width(FG_WEEKDAY, DAYS[s_now.tm_wday]);
    const bool wide = x0 + 8 + font_text_width(FG_DATE, text) <= room;
    const FontGroup g = wide ? FG_DATE : FG_WEEKDAY;
    const int x = x0 + (wide ? 8 : 6);
    if (draw) font_draw_text(g, text, x, 0, font_weekday_base(), ALIGN_LEFT, ink, DENSITY_FULL);
    return x + font_text_width(g, text);
  }
  if (modern_row()) {  // after the 14-segment weekday, in the same size
    const int x = (106 + dx <= room ? 70 : 66) + dx;
    if (draw) {
      draw_digit(x, WEEKDAY_Y, 17, h, d / 10, ink);
      draw_digit(x + 19, WEEKDAY_Y, 17, h, d % 10, ink);
    }
    return x + 36;
  }
  if (matrix_row()) {  // 5x5 dots, as wide as the weekday letters' (or a little narrower)
    const bool wide = 119 + dx <= room;
    const int x = (wide ? 78 : 77) + dx, px = wide ? 4 : 3, pitch = wide ? 21 : 17;
    if (draw) {
      draw_matrix(x, WEEKDAY_Y, MATRIX_DIGITS_5X5[d / 10], 5, 5, px, 6, px - 1, 5, ink);
      draw_matrix(x + pitch, WEEKDAY_Y, MATRIX_DIGITS_5X5[d % 10], 5, 5, px, 6, px - 1, 5, ink);
    }
    return x + pitch + 5 * px - 1;
  }
  // 7-segment digits as tall as the weekday letters, with a leading zero (05)
  const bool wide = 111 + dx <= room;
  const int w = wide ? 15 : 13, x = (wide ? 79 : 78) + dx;
  if (draw) {
    draw_digit(x, WEEKDAY_Y, w, h, d / 10, ink);
    draw_digit(x + w + 2, WEEKDAY_Y, w, h, d % 10, ink);
  }
  return x + 2 * w + 2;
}
static void draw_month_day(void) { month_day(true); }

// Degree mark: a round 7x7 ring, 2px thick.
static const char DEGREE_BITS[] =
  "..###.."
  ".#####."
  "##...##"
  "##...##"
  "##...##"
  ".#####."
  "..###..";

// Today's low and high and the feels-like temperature side by side in the bottom row, with short
// dividers between them. Each is a mark (fading chevrons or a thermometer, a triangle or a small
// thermometer, or LO / HI / FL: range_marks) and the number, centred together in its slot: only
// the digits it has (no unlit ones) and a minus only below zero (before the digits, or above the
// mark with triangles); no degree mark (the top row's temperature has one).
#define RANGE_DIGIT_W 13      // the digits' smallest size (they grow when the numbers are short)
#define RANGE_DIGIT_H 28  // (range_digit_h(RANGE_DIGIT_W))
#define RANGE_DIGIT_W_MAX 18  // (38 px tall)
#define RANGE_LOW_X 6     // the low's slot (each RANGE_SLOT_W wide, clear of corner brackets)
#define RANGE_HIGH_X 56   // the high's
#define RANGE_FEELS_X 106 // and the feels-like temperature's
#define RANGE_DIV_X 53    // the dividers between them
#define RANGE_DIV2_X 103
#define RANGE_SLOT_W 44   // each one's width
enum { RANGE_LOW, RANGE_HIGH, RANGE_FEELS };
// A filled vertical arrow, its tip up or down, centred on cx: `total` rows, of which `head` are the
// head (widening to `head_w`) and the rest a `shaft` px wide shaft.
static void draw_arrow(int cx, int top, bool up, int total, int head, int head_w, int shaft, GColor ink) {
  for (int i = 0; i < total; i++) {
    const int y = up ? top + i : top + total - 1 - i;  // i = 0 at the tip
    const int half = i < head ? (head_w - 1) * i / (2 * (head - 1)) : -1;
    if (half >= 0) fill(cx - half, y, 2 * half + 1, 1, ink, false);
    else fill(cx - (shaft - 1) / 2, y, shaft, 1, ink, false);
  }
}

// A chevron centred on cx, `h` rows tall and `w` px wide, its strokes `thick` px across, pointing
// up or down.
static void draw_chevron(int cx, int top, bool up, int h, int w, int thick, GColor ink) {
  for (int i = 0; i < h; i++) {
    const int y = up ? top + i : top + h - 1 - i;  // i = 0 at the point
    const int half = i * (w - 1) / (2 * (h - 1));
    const int l = cx - half, r = cx + half;
    if (r - l + 1 <= 2 * thick) fill(l, y, r - l + 1, 1, ink, false);
    else {
      fill(l, y, thick, 1, ink, false);
      fill(r - thick + 1, y, thick, 1, ink, false);
    }
  }
}

// The tall marks (26 px): three chevrons pointing down (the low) or up (the high), the one at the
// point solid and the two behind it fading into the LCD.
static void draw_tall_mark(int cx, int top, bool up, GColor ink) {
  for (int k = 0; k < 3; k++) {  // k = 0 at the point
    const int y = up ? top + 9 * k : top + 26 - 8 - 9 * k;
    draw_chevron(cx, y, up, 8, 13, 3, k == 0 ? ink : mix_color(ink, s_lcd, 3 - k));
  }
}

// A thermometer standing centred on cx: `total` rows, a hollow tube `shaft` px wide (1 px walls,
// a rounded top) on a solid round bulb `bulb` px across.
static void draw_thermometer(int cx, int top, int total, int bulb, int shaft, GColor ink) {
  const int tube = total - bulb + bulb / 2;  // the tube reaches into the bulb's middle
  const int l = cx - (shaft - 1) / 2, r = l + shaft - 1;
  fill(l + 1, top, shaft - 2, 1, ink, false);
  fill(l, top + 1, 1, tube - 1, ink, false);
  fill(r, top + 1, 1, tube - 1, ink, false);
  fill(cx, top + tube / 2, 1, tube - tube / 2, ink, false);  // the reading, half way up
  const int r2 = bulb * bulb, by = top + total - bulb;  // the bulb's top row
  for (int i = 0; i < bulb; i++) {
    const int dy = 2 * i + 1 - bulb;  // from the bulb's centre, in half pixels
    int half = 0;
    while ((2 * half + 2) * (2 * half + 2) + dy * dy <= r2) half++;
    fill(cx - half, by + i, 2 * half + 1, 1, ink, false);
  }
}

// LO / HI / FL in solid 3x5 dot-matrix letters (2x2 px dots), for the 7-segment style.
static void draw_small_letters(int x, int y, const char *text, GColor ink) {
  static const char *const L[] = { "#..", "#..", "#..", "#..", "###" };
  static const char *const O[] = { "###", "#.#", "#.#", "#.#", "###" };
  static const char *const H[] = { "#.#", "#.#", "###", "#.#", "#.#" };
  static const char *const I[] = { "###", ".#.", ".#.", ".#.", "###" };
  static const char *const F[] = { "###", "#..", "##.", "#..", "#.." };
  for (int k = 0; text[k]; k++) {
    const char *const *g = text[k] == 'L' ? L : text[k] == 'O' ? O : text[k] == 'H' ? H : text[k] == 'F' ? F : I;
    for (int r = 0; r < 5; r++) {
      for (int c = 0; c < 3; c++) {
        if (g[r][c] == '#') fill(x + 8 * k + 2 * c, y + 2 * r, 2, 2, ink, false);
      }
    }
  }
}

// Numbers made of only the digits they have, lit (no unlit 8s, whatever "Show unlit segments"
// says: they would only take up room where the number of digits changes), each `w` px wide and
// 2 px apart, except a narrow 1 (its segments, or dots, are on the right of a full-width digit).
static int one_width(int w) { return s_blocky ? w : s_matrix ? 3 * (w / 5) - 1 : 5; }

static int number_width(const char *text, int w) {
  int total = -2;
  for (int k = 0; text[k]; k++) total += (text[k] == '1' ? one_width(w) : w) + 2;
  return total;
}

static void draw_number(int x, int y, int w, int h, const char *text, GColor ink) {
  const bool ghosts = s_settings.ghosts;
  s_settings.ghosts = false;
  for (int k = 0; text[k]; k++) {
    if (text[k] == '1' && s_matrix && !s_blocky) draw_matrix_sign(x, y, h, true, w / 5, ink);
    else if (text[k] == '1' && !s_blocky) draw_segments(x + one_width(w) - w, y, w, h, SEG_B | SEG_C, SEG_B | SEG_C, ink);
    else draw_digit(x, y, w, h, text[k] == '-' ? DIGIT_MINUS : text[k] - '0', ink);
    x += (text[k] == '1' ? one_width(w) : w) + 2;
  }
  s_settings.ghosts = ghosts;
}

// The gap between a mark and its number (the letters of LO / HI / FL, and fonts' digits, have
// side bearings of their own).
static int range_gap(void) {
  return s_settings.range_marks == MARKS_LOHI ? 2 : font_active() ? 3 : 4;
}

// One value's layout at digit width `w` (or, in a font, in group `g`): its text, the mark's width,
// whether the minus is a bar before the digits (or, bar_above, over the mark when the number is
// too long for it there), and the whole width.
static const char *const RANGE_LETTERS[] = { "LO", "HI", "FL" };
#define RANGE_BAR_W 5
typedef struct {
  char text[6];
  int mw, nw, total;
  bool bar, bar_above;
} RangeLayout;

static RangeLayout range_layout(int t10, bool valid, int kind, int w, FontGroup g) {
  RangeLayout l;
  const bool font = font_active(), feels = kind == RANGE_FEELS;
  const bool tri = s_settings.range_marks == MARKS_TRIANGLES, lohi = s_settings.range_marks == MARKS_LOHI;
  const int temp = display_temp(t10), v = abs(temp), gap = range_gap();
  if (valid) snprintf(l.text, sizeof(l.text), "%d", v);
  else snprintf(l.text, sizeof(l.text), "--");
  l.mw = lohi ? (font ? font_text_width(FG_LABEL, RANGE_LETTERS[kind]) : 14) : tri ? (feels ? 7 : 13) : (feels ? 9 : 13);
  l.nw = font ? font_text_width(g, l.text) : number_width(l.text, w);
  l.bar = valid && temp < 0 && !tri;
  l.bar_above = false;
  l.total = l.mw + gap + (l.bar ? RANGE_BAR_W + 2 : 0) + l.nw;
  if (l.bar && l.total > RANGE_SLOT_W) {  // a long negative number: the minus over the mark
    l.bar = false;
    l.bar_above = true;
    l.total -= RANGE_BAR_W + 2;
  }
  return l;
}

// Whether a value fits its slot with a little air beside the dividers, its minus (if any) before
// the digits.
static bool range_fits(RangeLayout l) { return l.total <= RANGE_SLOT_W - 2 && !l.bar_above; }

// The digits' size in segments or dots, the same for all three values: as wide as the widest
// value lets them be in its slot (RANGE_DIGIT_W at least), and as tall in proportion.
static int range_digit_w(int lo, int hi, int feels, bool valid, bool feels_valid) {
  for (int w = RANGE_DIGIT_W_MAX; w > RANGE_DIGIT_W; w--) {
    if (range_fits(range_layout(lo, valid, RANGE_LOW, w, FG_RANGE)) &&
        range_fits(range_layout(hi, valid, RANGE_HIGH, w, FG_RANGE)) &&
        range_fits(range_layout(feels, feels_valid, RANGE_FEELS, w, FG_RANGE))) {
      return w;
    }
  }
  return RANGE_DIGIT_W;
}
static int range_digit_h(int w) { return 2 * w + 2; }  // (13 px wide: 28 tall)

// In a font: the range size, or the date's (a little smaller) when a number wouldn't fit its slot.
static FontGroup range_group(int lo, int hi, int feels, bool valid, bool feels_valid) {
  const bool fit = range_fits(range_layout(lo, valid, RANGE_LOW, 0, FG_RANGE)) &&
                   range_fits(range_layout(hi, valid, RANGE_HIGH, 0, FG_RANGE)) &&
                   range_fits(range_layout(feels, feels_valid, RANGE_FEELS, 0, FG_RANGE));
  return fit ? FG_RANGE : FG_DATE;
}

static void draw_range_value(int x, int t10, bool valid, int kind, int w, FontGroup g, GColor ink) {
  const bool font = font_active();
  const int h = font ? font_height(g) : range_digit_h(w);
  const int y = row3_base(h) - h, cy = y + h / 2;  // the digits' top and middle
  const bool high = kind == RANGE_HIGH, feels = kind == RANGE_FEELS;
  const bool tri = s_settings.range_marks == MARKS_TRIANGLES, lohi = s_settings.range_marks == MARKS_LOHI;
  const int GAP = range_gap();
  const bool neg = valid && display_temp(t10) < 0;
  // The mark's width, and the number's: its digits, and before them a minus only when below zero
  // (with the triangles, above the mark).
  const int label_h = font ? font_height(FG_LABEL) : 10;
  const RangeLayout l = range_layout(t10, valid, kind, w, g);
  const int mw = l.mw, total = l.total;
  const bool bar = l.bar, bar_above = l.bar_above;
  const char *const text = l.text, *const *const LETTERS = RANGE_LETTERS;
  // The mark and the number, centred in the slot.
  int mx = x + (RANGE_SLOT_W - total) / 2;
  if (mx < x - 2) mx = x - 2;
  const int cx = mx + mw / 2;
  if (tri) {  // a 13x7 triangle (or a 12 px thermometer), with a below-zero minus above it
    if (feels) draw_thermometer(cx, cy - 6, 12, 7, 5, ink);
    else draw_arrow(cx, cy - 4, high, 7, 7, 13, 0, ink);
    if (neg) fill(cx - 4, cy - 12, 9, 2, ink, false);
  } else if (lohi) {
    if (font) font_draw_text(FG_LABEL, LETTERS[kind], mx, 0, cy + label_h / 2, ALIGN_LEFT, ink, DENSITY_FULL);
    else draw_small_letters(mx, cy - 5, LETTERS[kind], ink);
    if (bar_above) fill(mx + (mw - RANGE_BAR_W) / 2, cy - label_h / 2 - 5, RANGE_BAR_W, 2, ink, false);
  } else {
    if (feels) draw_thermometer(cx, cy - 13, 26, 9, 5, ink);
    else draw_tall_mark(cx, cy - 13, high, ink);
    if (bar_above) fill(cx - 4, cy - 17, 9, 2, ink, false);
  }
  int nx = mx + mw + GAP;
  if (bar) {
    fill(nx, cy - 1, RANGE_BAR_W, font || s_matrix ? 2 : 3, ink, false);
    nx += RANGE_BAR_W + 2;
  }
  if (font) font_draw_text(g, text, nx, 0, y + h, ALIGN_LEFT, ink, DENSITY_FULL);
  else draw_number(nx, y, w, h, text, ink);
}

// The short divider between the low and the high (rows top..bottom), in the divider line style.
static void draw_range_divider(int x, int top, int bottom) {
  const GColor c = s_col[COL_RULES];
  switch (s_settings.line_style) {
    case LINES_SEGMENTED:
      for (int y = top; y <= bottom; y += 4) fill(x, y, 1, 2, c, false);
      break;
    case LINES_RULER:  // a line with a dot at each end
      fill(x, top + 4, 1, bottom - top - 7, c, false);
      fill(x, top + 2, 1, 1, c, false);
      fill(x, bottom - 2, 1, 1, c, false);
      break;
    case LINES_BRACKETS:  // fainter, so the corners frame the box
      fill(x, top + 6, 1, bottom - top - 11, mix_color(c, s_lcd, 2), false);
      break;
    case LINES_HUD:  // a small T on top
      fill(x, top + 3, 1, bottom - top - 5, c, false);
      fill(x - 1, top + 2, 3, 1, c, false);
      break;
    default:
      fill(x, top, 1, bottom - top + 1, c, false);
  }
}

// Measuring what was drawn (the battery lines up with the time's and the range digits' ink): a
// signature of each column (or row) of a rectangle, compared before and after drawing.
#define SIG_MAX 100
static void rect_sigs(int x0, int y0, int w, int h, bool cols, uint32_t *out) {
  const int n = cols ? w : h;
  for (int i = 0; i < n && i < SIG_MAX; i++) out[i] = 2166136261u;
  for (int y = y0; y < y0 + h; y++) {
    if (y < 0 || y >= PBL_DISPLAY_HEIGHT) continue;
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, y);
    for (int x = x0; x < x0 + w; x++) {
      const int i = cols ? x - x0 : y - y0;
      if (i >= SIG_MAX || x < row.min_x || x > row.max_x) continue;
      out[i] = (out[i] ^ row.data[x]) * 16777619u;
    }
  }
}
// The last index whose signature changed, or -1.
static int last_changed(const uint32_t *before, const uint32_t *after, int n) {
  for (int i = (n < SIG_MAX ? n : SIG_MAX) - 1; i >= 0; i--) if (before[i] != after[i]) return i;
  return -1;
}
static int s_time_ink_right = -1;    // the time's ink's right edge (exclusive), or -1
static int s_range_ink_bottom = -1;  // the low / high / feels-like ink's bottom row, or -1
#define TIME_SIG_X 100

static void draw_temperature_range(void) {
  const bool valid = range_valid(), feels_valid = weather_valid() && s_weather.has_feels;
  const int lo = s_weather.temp_min, hi = s_weather.temp_max, feels = s_weather.feels;
  const int w = font_active() ? RANGE_DIGIT_W : range_digit_w(lo, hi, feels, valid, feels_valid);
  const FontGroup g = font_active() ? range_group(lo, hi, feels, valid, feels_valid) : FG_RANGE;
  // (and where their ink ends at the bottom: the battery stands on the same row)
  static uint32_t sa[SIG_MAX], sb[SIG_MAX];
  const int sy = ROW3_LINE_Y, sh = PBL_DISPLAY_HEIGHT - ROW3_LINE_Y;
  rect_sigs(LCD_X, sy, ROW3_DIV_X - LCD_X, sh, false, sa);
  draw_range_value(RANGE_LOW_X, lo, valid, RANGE_LOW, w, g, s_col[COL_TOP_RIGHT]);
  draw_range_value(RANGE_HIGH_X, hi, valid, RANGE_HIGH, w, g, s_col[COL_TOP_RIGHT]);
  draw_range_value(RANGE_FEELS_X, feels, feels_valid, RANGE_FEELS, w, g, s_col[COL_TOP_RIGHT]);
  rect_sigs(LCD_X, sy, ROW3_DIV_X - LCD_X, sh, false, sb);
  const int last = last_changed(sa, sb, sh);
  s_range_ink_bottom = last < 0 ? -1 : sy + last;
  const int h = font_active() ? font_height(FG_RANGE) : range_digit_h(w);
  const int dh = h > RANGE_DIGIT_H ? h : RANGE_DIGIT_H, base = row3_base(dh);
  draw_range_divider(RANGE_DIV_X, base - dh - 2, base + 1);
  draw_range_divider(RANGE_DIV2_X, base - dh - 2, base + 1);
}

// Viewfinder corners of the box x0..x1, y0..y1 (the ones in `corners`): arms `a` px long, `t` thick.
enum { CORNER_TL = 1, CORNER_TR = 2, CORNER_BL = 4, CORNER_BR = 8 };
static void draw_brackets(int x0, int x1, int y0, int y1, int corners, int a, int t, GColor c) {
  if (corners & CORNER_TL) { fill(x0, y0, a, t, c, false); fill(x0, y0, t, a, c, false); }
  if (corners & CORNER_TR) { fill(x1 - a + 1, y0, a, t, c, false); fill(x1 - t + 1, y0, t, a, c, false); }
  if (corners & CORNER_BL) { fill(x0, y1 - t + 1, a, t, c, false); fill(x0, y1 - a + 1, t, a, c, false); }
  if (corners & CORNER_BR) {
    fill(x1 - a + 1, y1 - t + 1, a, t, c, false);
    fill(x1 - t + 1, y1 - a + 1, t, a, c, false);
  }
}

// The lines between the time and the bottom row and between its two boxes, in
// the chosen style.
// With the weather panel part of the bottom bar and the Center tab edge, the tab moves from the
// LCD's bottom edge to the panel's top: the panel's line runs 3 px lower from the left edge to just
// past its middle, then steps back up at 45 degrees. How far it dips at column x.
#define PANEL_TAB_W 68
static int panel_tab_dip(int x) {
  if (s_settings.weather_panel != PANEL_BAR || s_settings.edge_style != EDGE_TAB) return 0;
  const int d = (LCD_X + ROW3_DIV_X + PANEL_TAB_W) / 2 - 1 - x;
  return d < 0 ? 0 : d > 3 ? 3 : d;
}

static void draw_rules(void) {
  const GColor c = s_col[COL_RULES];
  const int y0 = ROW3_LINE_Y, yb = LCD_Y + LCD_H - 1, xd = ROW3_DIV_X;
  if (s_settings.line_style == LINES_BRACKETS) {  // no lines: the box's four corners, except the
    // bottom-left while the LCD's own corner brackets are there (the matching window edge), 2 px
    // below them
    const int outer_bottom = s_settings.edge_style == EDGE_MATCH ? 0 : CORNER_BL;
    draw_brackets(2, xd - 3, y0 + 1, yb - 1, CORNER_TL | CORNER_TR | CORNER_BR | outer_bottom, 10, 2, c);
    return;
  }
  // The HUD chamfer's path: a short tip bent down at the left end, the line along the top of the
  // box, a 45-degree arm down into the divider, and the divider. HUD chamfer draws it 2 px thick;
  // Segmented in 6 px dashes; Ruler ticks as a hairline with ticks (into the box from the line,
  // a longer one every 32 px, and beside the divider every 8).
  const int arm = 12, style = s_settings.line_style;
  int k = 0;  // the steps along the path, for the dashes
  const int yt = y0 + panel_tab_dip(7);  // (lower with a panel's tab)
  for (int i = 4; i >= 0; i--, k++) {  // the tip, up to the line
    if (style == LINES_RULER) fill(6 - i, yt + i, 1, 1, c, false);
    else if (style != LINES_SEGMENTED || k % 9 < 6) fill(6 - i, yt + i, 2, 1, c, false);
  }
  for (int x = 7; x < xd - arm; x++, k++) {  // the line (stepping down around a panel's tab)
    const int y = y0 + panel_tab_dip(x), step = panel_tab_dip(x - 1) != panel_tab_dip(x);
    if (style == LINES_RULER) {
      fill(x, y, 1, 1 + step, c, false);
      if (x % 8 == 4) fill(x, y + 1, 1, x % 32 == 4 ? 3 : 1, c, false);
    } else if (style != LINES_SEGMENTED || k % 9 < 6) {
      fill(x, y, 1, 2 + step, c, false);
    }
  }
  for (int i = 0; i < arm; i++, k++) {  // the arm
    if (style == LINES_RULER) fill(xd - arm + i, y0 + i, 1, 1, c, false);
    else if (style != LINES_SEGMENTED || k % 9 < 6) fill(xd - arm + i, y0 + i, 2, 1, c, false);
  }
  // The divider (with the panel part of the bottom bar, down to the screen's bottom).
  const int ye = panel_bar() ? PBL_DISPLAY_HEIGHT - 1 : yb;
  for (int y = y0 + arm - 1; y <= ye; y++, k++) {
    if (style == LINES_RULER) {
      fill(xd, y, 1, 1, c, false);
      if ((y - y0) % 8 == 0) fill(xd + 1, y, 2, 1, c, false);
    } else if (style != LINES_SEGMENTED || k % 9 < 6) {
      fill(xd, y, 2, 1, c, false);
    }
  }
}

// The window edge styles of their own, on both edges (`top` and `bottom` are the 2 px bands' first
// rows). Outward means into the case, inward into the LCD.
static void draw_lcd_edge_style(GColor c, int top, int bottom) {
  switch (s_settings.edge_style) {
    case EDGE_TAB: {  // a 2 px line that steps 3 px out into the case around a raised centre section
      const int x0 = 66, x1 = LCD_W - 66, rise = 3;
      for (int e = 0; e < 2; e++) {
        const int y = e ? bottom : top, out = e ? 1 : -1;  // out: away from the LCD
        // The LCD reaches up (down) into the raised section.
        fill(x0 + 2, e ? y : y + 2 - rise, x1 - x0 - 4, rise, s_lcd, false);
        fill(LCD_X, y, x0 - LCD_X, 2, c, false);
        fill(x1, y, LCD_W - x1, 2, c, false);
        fill(x0 + rise, y + out * rise, x1 - x0 - 2 * rise, 2, c, false);
        for (int i = 0; i <= rise; i++) {
          fill(x0 + i, y + out * i, 2, 2, c, false);
          fill(x1 - 2 - i, y + out * i, 2, 2, c, false);
        }
      }
      break;
    }
    case EDGE_NOTCHED:  // a 2 px line with three small gaps, its ends bent 45 degrees into the LCD
      for (int e = 0; e < 2; e++) {
        const int y = e ? bottom : top, in = e ? -1 : 1;
        int x = 6;
        static const uint8_t GAPS[] = { 48, 98, 148 };  // each gap is 4 px
        for (unsigned g = 0; g <= ARRAY_LENGTH(GAPS); g++) {
          const int end = g < ARRAY_LENGTH(GAPS) ? GAPS[g] : LCD_W - 6;
          fill(x, y, end - x, 2, c, false);
          x = end + 4;
        }
        for (int i = 1; i <= 4; i++) {
          const int row = y + in * i + (e ? 1 : 0);
          fill(6 - i, row, 2, 1, c, false);
          fill(LCD_W - 7 + i, row, 2, 1, c, false);
          // The LCD's corners outside the bends are the case's.
          fill(0, row, 6 - i, 1, s_col[COL_CASE], false);
          fill(LCD_W - 5 + i, row, 5 - i, 1, s_col[COL_CASE], false);
        }
      }
      break;
    default:
      break;
  }
}

// The LCD window's top and bottom edges (the 2px bands between it and the case) in the divider
// line style, in the dividers' colour. Solid keeps the plain edge drawn in canvas_update.
static void draw_lcd_edges(void) {
  // The window edge colour with custom colours; otherwise the dividers' colour (the plain theme's
  // edge is black, which a black case would hide).
  const GColor c = s_colors.enabled ? s_col[COL_EDGE] : s_col[COL_RULES];
  const int top = LCD_Y - 2, bottom = LCD_Y + LCD_H;  // each band is 2 rows
  if (s_settings.edge_style != EDGE_MATCH) {
    draw_lcd_edge_style(c, top, bottom);
    return;
  }
  switch (s_settings.line_style) {
    case LINES_SEGMENTED:
      for (int x = 2; x < LCD_W - 2; x += 9) {
        const int w = x + 6 > LCD_W - 2 ? LCD_W - 2 - x : 6;
        fill(x, top, w, 2, c, false);
        fill(x, bottom, w, 2, c, false);
      }
      break;
    case LINES_RULER:  // 2 px lines, with ticks pointing into the LCD
      fill(LCD_X, top, LCD_W, 2, c, false);
      fill(LCD_X, bottom, LCD_W, 2, c, false);
      for (int x = 4; x < LCD_W; x += 8) {
        const int len = x % 32 == 4 ? 5 : 2;
        fill(x, top + 2, 1, len, c, false);
        fill(x, bottom - len, 1, len, c, false);
      }
      break;
    case LINES_BRACKETS:  // only the LCD's four corners, bolder than the bottom row's
      draw_brackets(LCD_X, LCD_X + LCD_W - 1, top, bottom + 1, CORNER_TL | CORNER_TR | CORNER_BL | CORNER_BR,
                    14, 2, c);
      break;
    case LINES_HUD:  // lines with 45-degree tips bent into the LCD, like the main divider's ends
      fill(6, top, LCD_W - 12, 2, c, false);
      fill(6, bottom, LCD_W - 12, 2, c, false);
      for (int i = 1; i <= 4; i++) {
        fill(6 - i, top + i, 2, 1, c, false);
        fill(LCD_W - 7 + i, top + i, 2, 1, c, false);
        fill(6 - i, bottom + 1 - i, 2, 1, c, false);
        fill(LCD_W - 7 + i, bottom + 1 - i, 2, 1, c, false);
      }
      break;
    default:
      break;
  }
}

static void draw_icon_2x(int x, int y, const char *const *rows, int n, GColor c, int density);

// The weather layout's top row, right of the weekday: a picture of the weather and the current
// temperature in the digit style (two digits WX_H px tall, a minus slot, the degree mark; no
// picture while there is no recent weather). It reaches below the weekday, down to WX_H.
// The temperature's left edge in the top row: its digits ending before the degree mark (in a
// font, or lit segments or dots 16 px wide), with a minus only below zero.
// With no bottom bar, the temperature (its degree mark) ends on the right edge the steps scale, the
// status row and the battery share; otherwise on the time's.
#define TEMP_DX (NO_BAR ? STEPS_COL_RIGHT - 190 : 0)
static int top_temp_start(void) {
  const bool valid = weather_valid();
  const int temp = display_temp(s_weather.temp);
  char text[6];
  if (font_active()) {
    if (valid) snprintf(text, sizeof(text), "%d", temp);
    else snprintf(text, sizeof(text), "--");
    return 182 + TEMP_DX - font_text_width(FG_RANGE, text);
  }
  if (valid) snprintf(text, sizeof(text), "%d", abs(temp));
  else snprintf(text, sizeof(text), "--");
  return 182 + TEMP_DX - number_width(text, 16) - (valid && temp < 0 ? 9 : 0);
}

// A scratch rectangle (the LCD's top right) for drawing something, measuring its ink and wiping it.
#define SAVE_X 110
#define SAVE_W (LCD_X + LCD_W - SAVE_X)
#define SAVE_H 80
static int s_day_ink_top = -1;  // the weekday's and day's ink top as last drawn, or -1
static void save_rect(int y0, bool restore);
static bool saved_ink_of(int y0, const GColor *strong, int *l, int *t, int *r, int *b);
static void draw_weather_box(void) {
  // 13x13 pictures, drawn at twice the size.
  static const char *const SUN[] = { "......#......", ".#....#....#.", "..#.......#..", ".....###.....",
    "....#####....", "...#######...", "##.#######.##", "...#######...", "....#####....", ".....###.....",
    "..#.......#..", ".#....#....#.", "......#......" };
  static const char *const MOON[] = { "....#####....", "..####.......", ".###.........", ".##..........",
    "###..........", "###..........", "###..........", "###.........#", ".###.......##", ".#####...###.",
    "..#########..", "....#####...." };
  static const char *const PARTLY[] = { ".........#...", "......#.....#", "........###..", ".......#####.",
    "...###.#####.", "..#####.###..", ".#######.....", ".########....", "###########..", "############.",
    "############.", ".##########.." };
  static const char *const PARTLY_NIGHT[] = { "..........##.", "........##...", ".......##....", ".......##....",
    "...###..##...", "..#####..####", ".#######.....", ".########....", "###########..", "############.",
    "############.", ".##########.." };
  static const char *const CLOUD[] = { "......###....", "....#######..", "..##########.", ".############",
    "#############", "#############", ".###########." };
  static const char *const RAIN[] = { "......###....", "....#######..", "..##########.", ".############",
    "#############", "#############", ".###########.", ".............", "..#...#...#..", ".#...#...#...",
    "#...#...#...." };
  static const char *const SNOW[] = { "......###....", "....#######..", "..##########.", ".############",
    "#############", "#############", ".###########.", ".............", ".#...#...#...", "...#...#...#.",
    ".#...#...#..." };
  static const char *const STORM[] = { "......###....", "....#######..", "..##########.", ".############",
    "#############", "#############", ".###########.", "......##.....", ".....##......", "....#####....",
    "......##.....", ".....##......" };
  static const char *const FOG[] = { "#############", ".............", "..##########.", ".............",
    "#############", ".............", ".##########.." };
  static const struct { const char *const *rows; uint8_t n; } ICONS[WX_COUNT] = {
    [WX_SUN] = { SUN, ARRAY_LENGTH(SUN) }, [WX_MOON] = { MOON, ARRAY_LENGTH(MOON) },
    [WX_PARTLY] = { PARTLY, ARRAY_LENGTH(PARTLY) }, [WX_PARTLY_NIGHT] = { PARTLY_NIGHT, ARRAY_LENGTH(PARTLY_NIGHT) },
    [WX_CLOUD] = { CLOUD, ARRAY_LENGTH(CLOUD) }, [WX_RAIN] = { RAIN, ARRAY_LENGTH(RAIN) },
    [WX_SNOW] = { SNOW, ARRAY_LENGTH(SNOW) }, [WX_STORM] = { STORM, ARRAY_LENGTH(STORM) },
    [WX_FOG] = { FOG, ARRAY_LENGTH(FOG) },
  };
  const GColor ink = s_col[COL_RIGHT];
  const int y = BOX_TOP, h = WX_H;
  const bool valid = weather_valid();
  const int temp = display_temp(s_weather.temp), v = abs(temp);
  const bool neg = valid && temp < 0;
  // The picture in the middle of the room between the day of the month and the temperature (at
  // least 3 px from each).
  const int date_end = month_day(false), start = top_temp_start();
  int icon_x = (date_end + start - 26) / 2;
  if (icon_x > start - 3 - 26) icon_x = start - 3 - 26;
  if (icon_x < date_end + 3) icon_x = date_end + 3;
  char text[6];
  if (valid) snprintf(text, sizeof(text), "%d", font_active() ? temp : v);
  else snprintf(text, sizeof(text), "--");
  const int c = s_weather.condition;
  if (valid && c > WX_NONE && c < WX_COUNT) {
    draw_icon_2x(icon_x, y + (h - 2 * ICONS[c].n) / 2, ICONS[c].rows, ICONS[c].n, ink, DENSITY_FULL);
  }
  if (font_active()) {  // right-aligned before the degree mark, centred on the digits' height
    // (or, with the weekday's ink top known, the digits' ink top on it -- a flat-topped 7 drawn,
    // measured and wiped first -- and the degree mark's top level with them)
    int base = y + (h + font_height(FG_RANGE)) / 2, deg_top = y + (h - font_height(FG_RANGE)) / 2;
    if (s_day_ink_top >= 0) {
      int l, t, r, b;
      save_rect(0, false);
      font_draw_text(FG_RANGE, "7", SAVE_X + 10, 0, base, ALIGN_LEFT, ink, DENSITY_FULL);
      const bool any = saved_ink_of(0, &ink, &l, &t, &r, &b);
      save_rect(0, true);
      if (any) base += s_day_ink_top - t, deg_top = s_day_ink_top;
    }
    font_draw_text(FG_RANGE, text, start, 0, base, ALIGN_LEFT, ink, DENSITY_FULL);
    draw_dots(184 + TEMP_DX, deg_top, DEGREE_BITS, 7, 7, 1, 1, true, ink);
    return;
  }
  // In segments or dots: a minus only below zero, then lit digits 16 px wide (a narrow 1); their top
  // (an 8's, drawn, measured and wiped first) and the degree mark's level with the weekday's.
  int dy = 0;
  if (s_day_ink_top >= 0) {
    int l, t, r, b;
    save_rect(0, false);
    draw_number(SAVE_X + 10, y, 16, h, "8", ink);
    if (saved_ink_of(0, &ink, &l, &t, &r, &b)) dy = s_day_ink_top - t;
    save_rect(0, true);
  }
  if (neg && s_matrix) draw_matrix_sign(start, y + dy, h, false, 3, ink);
  else if (neg) draw_segments(start, y + dy, 7, h, SEG_G, SEG_G, ink);
  draw_number(start + (neg ? 9 : 0), y + dy, 16, h, text, ink);
  draw_dots(184 + TEMP_DX, s_day_ink_top >= 0 ? s_day_ink_top : y, DEGREE_BITS, 7, 7, 1, 1, true, ink);
}

// The dotted LCD background: the unlit segments' colour on a quarter of the background's pixels
// (the same ordered dither as the unlit segments), wherever the background shows, in the LCD and
// the Center tab edge's raised middle.
#define LCD_DOTS_DENSITY 4
static void draw_lcd_dots(void) {
  const bool tab = s_settings.edge_style == EDGE_TAB && !panel_bar(), bar = panel_bar();
  for (int y = LCD_Y - 3; y < PBL_DISPLAY_HEIGHT; y++) {
    const bool in_lcd = y >= LCD_Y && y < LCD_Y + LCD_H;
    if (!in_lcd && !(bar && y >= LCD_Y) && !(tab && y < LCD_Y + LCD_H + 3)) continue;
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, y);
    const int x0 = in_lcd ? LCD_X : bar ? BAR_COL_X : 68, x1 = in_lcd || bar ? LCD_X + LCD_W : LCD_W - 68;
    for (int x = x0; x < x1; x++) {
      if (row.data[x] == s_lcd.argb && BAYER4[y & 3][x & 3] < LCD_DOTS_DENSITY) row.data[x] = s_ghost.argb;
    }
  }
}

// The bottom bezel's 25% dots: the case colour a third of the way to white (on a dark case) or
// black (on a light one).
#define BEZEL_DOTS_DENSITY 4
static GColor dot_color_on(GColor c) { return mix_color(c, is_dark(c) ? GColorWhite : GColorBlack, 2); }
static GColor bezel_dot_color(void) { return dot_color_on(s_col[COL_CASE]); }

// The weather panel as part of the bottom bar: the case colour (Bottom bar color), or with custom
// colours the weather panel background colour; its numbers, arrows and FL in the weather panel text
// colour; at night (night mode), black with white numbers.
static GColor bar_bg(void) { return s_night ? GColorBlack : s_colors.enabled ? s_col[COL_PANEL] : s_col[COL_CASE]; }
// (A text colour the same as the bar's, which wouldn't show at all, gives way to black or white.)
static GColor bar_ink(void) {
  if (s_night) return GColorWhite;
  const GColor ink = s_col[COL_TOP_RIGHT], bg = bar_bg();
  if (ink.argb == bg.argb) return is_dark(bg) ? GColorWhite : GColorBlack;
  return ink;
}

// The bottom bezel's dots, wherever its case colour shows (the LCD window edge stays as it is),
// including the LCD's bottom corners the Notched window edge cuts off.
static void draw_bezel_dots(void) {
  if (!s_settings.bottom_dots) return;
  const GColor dot = bezel_dot_color();
  for (int y = LCD_Y + LCD_H - 4; y < PBL_DISPLAY_HEIGHT; y++) {
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, y);
    const bool corners = y < LCD_Y + LCD_H;  // in the LCD: only its cut corners (5 px at each end)
    for (int x = row.min_x; x <= row.max_x; x++) {
      if (corners && (s_settings.edge_style != EDGE_NOTCHED || (x > LCD_X + 4 && x < LCD_X + LCD_W - 5))) continue;
      if (panel_bar() && x >= BAR_COL_X) break;  // (the LCD there)
      if (row.data[x] == s_col[COL_CASE].argb && BAYER4[y & 3][x & 3] < BEZEL_DOTS_DENSITY) row.data[x] = dot.argb;
    }
  }
}

// The weather panel (the low / high / feels-like box, left of the divider under the rule): the
// LCD's own background, shaded in the panel colour, or that colour's dots on a quarter of it; or
// part of the bottom bezel: the case colour (and its dots), with no window edge between them.
#define PANEL_DOTS_DENSITY 4
static void draw_weather_panel(void) {
  if (s_settings.weather_panel == PANEL_PLAIN) return;
  if (s_settings.weather_panel == PANEL_BAR) {
    const GColor c = bar_bg(), dot = dot_color_on(c);
    for (int y = ROW3_LINE_Y; y < PBL_DISPLAY_HEIGHT; y++) {  // (down through the bar)
      GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, y);
      const int i = y - ROW3_LINE_Y;
      const int it = i - panel_tab_dip(7), x0 = it <= 4 ? 7 - it : LCD_X, x1 = i < 12 ? ROW3_DIV_X - 12 + i : ROW3_DIV_X;
      for (int x = x0 > 0 ? x0 : 0; x < x1; x++) {
        if (i < panel_tab_dip(x)) continue;  // above the line (lower in the tab)
        row.data[x] = s_settings.bottom_dots && BAYER4[y & 3][x & 3] < BEZEL_DOTS_DENSITY ? dot.argb : c.argb;
      }
      // Right of the divider, the LCD, over the window's bottom edge and the bar.
      if (y >= LCD_Y + LCD_H - 5)
        for (int x = BAR_COL_X; x < LCD_X + LCD_W; x++) row.data[x] = s_lcd.argb;
    }
    return;
  }
  // With the Center tab edge, the LCD reaches 3 rows further down in the middle: the panel too.
  const GColor c = s_col[COL_PANEL];
  const bool shaded = s_settings.weather_panel == PANEL_SHADED, tab = s_settings.edge_style == EDGE_TAB;
  // Inside the divider's chamfered corners (all but Corner brackets: see draw_rules).
  const bool chamfer = s_settings.line_style != LINES_BRACKETS;
  for (int y = ROW3_LINE_Y; y < LCD_Y + LCD_H + (tab ? 3 : 0); y++) {
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, y);
    const bool below = y >= LCD_Y + LCD_H;  // in the tab: only its LCD part
    const int i = y - ROW3_LINE_Y;
    const int x0 = chamfer && i <= 4 ? 7 - i : LCD_X, x1 = chamfer && i < 12 ? ROW3_DIV_X - 12 + i : ROW3_DIV_X;
    for (int x = x0; x < x1; x++) {
      if (below && row.data[x] != s_lcd.argb) continue;
      if (shaded || BAYER4[y & 3][x & 3] < PANEL_DOTS_DENSITY) row.data[x] = c.argb;
    }
  }
}

// One display level lighter (+1) or darker (-1) in each channel.
static GColor shift_level(GColor c, int d) {
  uint8_t v = c.argb & 0xC0;
  for (int sh = 0; sh < 6; sh += 2) {
    int l = ((c.argb >> sh) & 3) + d;
    v |= (uint8_t)((l < 0 ? 0 : l > 3 ? 3 : l) << sh);
  }
  return (GColor){ .argb = v };
}
static void panel_px(int x, int y, GColor c) {
  GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, y);
  const uint8_t v = row.data[x];
  if (v == bar_bg().argb || v == dot_color_on(bar_bg()).argb) row.data[x] = c.argb;
}
// With the panel part of the bottom bar, a bevel: a highlight (a level lighter) just inside its lit
// edges (the tip, the top line and the arm), and a shade (a level darker) just inside the divider.
static void draw_panel_bevel(void) {
  if (s_settings.weather_panel != PANEL_BAR) return;
  const GColor cc = bar_bg(), hl = shift_level(cc, 1), sh = shift_level(cc, -1);
  const int y0 = ROW3_LINE_Y, xd = ROW3_DIV_X, arm = 12;
  const int yt = y0 + panel_tab_dip(7);
  for (int i = 2; i <= 4; i++) panel_px(8 - i, yt + i, hl);
  for (int x = 7; x < xd - arm; x++) {
    const int d = panel_tab_dip(x) > panel_tab_dip(x - 1) ? panel_tab_dip(x) : panel_tab_dip(x - 1);
    panel_px(x, y0 + d + 2, hl);
  }
  for (int i = 2; i < arm; i++) panel_px(xd - arm + i - 1, y0 + i, hl);
  for (int y = y0 + arm; y < PBL_DISPLAY_HEIGHT; y++) panel_px(xd - 1, y, sh);
}

// A rectangle of the framebuffer, kept while the battery is tried out on the LCD's background.
static uint8_t s_save[SAVE_H][SAVE_W];
static void save_rect(int y0, bool restore) {
  for (int r = 0; r < SAVE_H; r++) {
    const int y = y0 + r;
    if (y < 0 || y >= PBL_DISPLAY_HEIGHT) continue;
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, y);
    for (int c = 0; c < SAVE_W; c++) {
      const int x = SAVE_X + c;
      if (x < row.min_x || x > row.max_x) continue;
      if (restore) row.data[x] = s_save[r][c];
      else s_save[r][c] = row.data[x], row.data[x] = s_lcd.argb;
    }
  }
}
// The ink drawn since save_rect (what isn't the LCD's background; with `strong`, only pixels in
// `strong`'s colour or two thirds of the way to it, not faint edges): its box, or false if none.
static bool saved_ink_of(int y0, const GColor *strong, int *l, int *t, int *r, int *b);
static bool saved_ink(int y0, int *l, int *t, int *r, int *b) { return saved_ink_of(y0, NULL, l, t, r, b); }
static bool saved_ink_of(int y0, const GColor *strong, int *l, int *t, int *r, int *b) {
  const uint8_t s1 = strong ? strong->argb : 0, s2 = strong ? mix_color(*strong, s_lcd, 2).argb : 0;
  *l = *t = 1 << 14, *r = *b = -1;
  for (int rr = 0; rr < SAVE_H; rr++) {
    const int y = y0 + rr;
    if (y < 0 || y >= PBL_DISPLAY_HEIGHT) continue;
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, y);
    for (int c = 0; c < SAVE_W; c++) {
      const int x = SAVE_X + c;
      if (x < row.min_x || x > row.max_x || row.data[x] == s_lcd.argb) continue;
      if (strong && row.data[x] != s1 && row.data[x] != s2) continue;
      if (x < *l) *l = x;
      if (x > *r) *r = x;
      if (y < *t) *t = y;
      if (y > *b) *b = y;
    }
  }
  return *r >= 0;
}

// Everything on the white LCD panel, drawn straight into the framebuffer.
static void draw_lcd(void) {
  draw_lcd_edges();
  use_digits(AREA_DAY);
  if (font_active()) {  // centred on the indicators' row (2 px left: the letters have side bearings)
    font_draw_text(FG_WEEKDAY, DAYS[s_now.tm_wday], weekday_x() - 2, 0, font_weekday_base(), ALIGN_LEFT,
                   s_col[COL_WEEKDAY], DENSITY_FULL);
  } else if (modern_row()) {
    draw_seg14_text(weekday_x(), WEEKDAY_Y, 17, BOX_BOTTOM - BOX_TOP, 19, DAYS[s_now.tm_wday], s_col[COL_WEEKDAY]);
  } else {
    draw_day(weekday_x(), WEEKDAY_Y, DAYS[s_now.tm_wday], s_col[COL_WEEKDAY]);
  }
  draw_month_day();
  {  // (the weekday's and day's ink top, which the temperature's lines up with)
    // (solid ink: its colour or two thirds of the way to it, as saved_ink_of counts)
    const uint8_t s1 = s_col[COL_WEEKDAY].argb, s2 = mix_color(s_col[COL_WEEKDAY], s_lcd, 2).argb;
    s_day_ink_top = -1;
    for (int y = 0; y < BOX_TOP + WX_H && s_day_ink_top < 0; y++) {
      GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, y);
      for (int x = row.min_x; x < SAVE_X && x <= row.max_x; x++)
        if (row.data[x] == s1 || row.data[x] == s2) { s_day_ink_top = y; break; }
    }
  }
  use_digits(AREA_TIME);
  {  // (and where its ink ends on the right)
    static uint32_t a[SIG_MAX], b[SIG_MAX];
    const int y0 = TIME_Y - 4, h = TIME_H + 8, w = LCD_X + LCD_W - TIME_SIG_X;
    rect_sigs(TIME_SIG_X, y0, w, h, true, a);
    draw_time();
    rect_sigs(TIME_SIG_X, y0, w, h, true, b);
    const int i = last_changed(a, b, w);
    s_time_ink_right = i < 0 ? -1 : TIME_SIG_X + i + 1;
    // (its rows: an 8 in the last digit's box, or in a font each digit there, the rows most of them
    // reach (round ones overshoot flat ones by a pixel) -- drawn, measured and wiped)
    const int sy = TIME_Y - 2, n = font_active() ? 10 : 1;
    int tops[10], bots[10], rights[10], m = 0;
    for (int d = 0; d < n; d++) {
      int l, t, r, b2;
      save_rect(sy, false);
      if (font_active()) font_draw_centered(FG_TIME, '0' + d, TIME_RIGHT - TIME_W / 2,
                                            TIME_Y + (TIME_H + font_height(FG_TIME)) / 2, s_col[COL_MINUTES]);
      else draw_digit(TIME_RIGHT - TIME_W, TIME_Y, TIME_W, TIME_H, 8, s_col[COL_MINUTES]);
      if (saved_ink_of(sy, &s_col[COL_MINUTES], &l, &t, &r, &b2)) tops[m] = t, bots[m] = b2, rights[m] = r, m++;
      save_rect(sy, true);
    }
    s_time_top = s_time_bottom = s_time_right = -1;
    for (int c = 0, ct = 0, cb = 0, cr = 0; c < m; c++) {
      int kt = 0, kb = 0, kr = 0;
      for (int j = 0; j < m; j++) kt += tops[j] == tops[c], kb += bots[j] == bots[c], kr += rights[j] == rights[c];
      if (kt > ct) ct = kt, s_time_top = tops[c];
      if (kb > cb) cb = kb, s_time_bottom = bots[c];
      if (kr > cr) cr = kr, s_time_right = rights[c];
    }
  }
  use_digits(AREA_OTHER);
  draw_weather_panel();
  draw_rules();
  draw_panel_bevel();
  // (a font's edges blend into a shaded panel; on the bezel, the numbers are in its text colour,
  // and fade into the case)
  const bool bar = s_settings.weather_panel == PANEL_BAR;
  if (s_settings.weather_panel == PANEL_SHADED) s_text_bg = s_col[COL_PANEL];
  const GColor lcd = s_lcd, text = s_col[COL_TOP_RIGHT], rules = s_col[COL_RULES];
  if (bar) {
    s_text_bg = s_lcd = bar_bg();
    s_col[COL_TOP_RIGHT] = bar_ink();
    // (the dividers: with custom colours their own colour, unless it wouldn't show on the bar; else
    // a third of the way from the bar's colour to the numbers')
    s_col[COL_RULES] = s_colors.enabled && !s_night && rules.argb != bar_bg().argb ? rules : mix_color(bar_ink(), bar_bg(), 1);
  }
  s_solid_digits = true;
  draw_temperature_range();
  s_solid_digits = false;
  s_lcd = lcd;
  s_col[COL_TOP_RIGHT] = text;
  s_col[COL_RULES] = rules;
  s_text_bg = (GColor){ .argb = 0 };
  {  // (and where the temperature's ink ends at the bottom: the steps scale's top keeps 4 px under it)
    static uint32_t a[SIG_MAX], b[SIG_MAX];
    const int x0 = top_temp_start() - 3, h = BOX_TOP + WX_H + 26;  // (the icon ends 4 px or more before it)
    rect_sigs(x0, 0, LCD_X + LCD_W - x0, h, false, a);
    draw_weather_box();
    rect_sigs(x0, 0, LCD_X + LCD_W - x0, h, false, b);
    s_temp_ink_bottom = last_changed(a, b, h);
    s_temp_ink_top = -1;
    for (int k = 0; k < h && k < SIG_MAX; k++) if (a[k] != b[k]) { s_temp_ink_top = k; break; }
  }
  draw_steps();  // (after the time and the temperature: it lines up with both)
  if (s_settings.lcd_dots) draw_lcd_dots();
}

// A small 1-bit picture ('#' = ink), drawn pixel by pixel through the graphics API.
static void draw_icon(GContext *ctx, int x, int y, const char *const *rows, int n, GColor color) {
  graphics_context_set_fill_color(ctx, color);
  for (int r = 0; r < n; r++) {
    for (int c = 0; rows[r][c]; c++) {
      if (rows[r][c] == '#') graphics_fill_rect(ctx, GRect(x + c, y + r, 1, 1), 0, GCornerNone);
    }
  }
}

// The battery icon: an 18x10 outline with a terminal, filled to the charge level, with a bolt
// while charging (cut out of the fill, or drawn in the ink when the fill is too short for it).

// Bottom bezel: a heart and the latest heart rate, the next sunrise or sunset, and the custom label.
// The chance of rain in the next hour on the bottom bezel, in the label's place, while it is above
// 0% (and the weather recent): a pill in the label's colour with a raindrop and the percentage,
// in the bezel font's smaller size. Returns whether it was drawn.
static bool in_round_rect(int px, int py, int x, int y, int w, int h, int r);
static int s_rain_right;  // the rain's visible right edge (exclusive), in the status row
static bool draw_rain_pill(GContext *ctx, int left) {
  static const char *const DROP[] = { "...#...", "..###..", ".#####.", ".#####.", "#######", "#######", "#######",
                                      ".#####.", "..###.." };
  if (!rain_shown()) return false;
  char text[6];
  snprintf(text, sizeof(text), "%d%%", s_weather.rain - 1);
  enum { DROP_W = 7, PAD = 5, GAP = 3, H = 17, R = 5 };
  const int tw = bezel_text_width(BG_SMALL, text), w = PAD + DROP_W + GAP + tw + PAD;
  // In the middle of the bezel (below the Center tab edge's raised middle).
  // (With no bottom bar, in the status row from `left`, after the heart rate.)
  const int top = PBL_DISPLAY_HEIGHT - BEZEL_H + (s_settings.edge_style == EDGE_TAB ? 3 : 0);
  const bool bare = panel_bar() && s_col[COL_LABEL].argb == s_lcd.argb;  // (the pill unseen on the LCD: its drop where the pill would start)
  const int x = panel_bar() ? left - (bare ? PAD : 0) : (PBL_DISPLAY_WIDTH - w) / 2, y = panel_bar() ? STATUS_MID - H / 2 : top + (PBL_DISPLAY_HEIGHT - top - H) / 2;
  // Its text as on a lit indicator pill: black, except in a pill darker than dark gray, where it is
  // the case's colour, or white on a dark case.
  const GColor pill = s_col[COL_LABEL], bg = s_col[COL_CASE];
  const GColor ink = pill_is_dark(pill) ? (pill_is_dark(bg) ? GColorWhite : bg) : GColorBlack;
  if (!(s_fb = graphics_capture_frame_buffer(ctx))) return false;
  for (int yy = y; yy < y + H; yy++) {
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, yy);
    for (int xx = x; xx < x + w; xx++) {
      if (in_round_rect(xx, yy, x, y, w, H, R)) row.data[xx] = pill.argb;
    }
  }
  bezel_draw_text_on(BG_SMALL, text, x + PAD + DROP_W + GAP, y + (H - BEZEL_CAP[BG_SMALL]) / 2, ink, pill, DENSITY_FULL);
  graphics_release_frame_buffer(ctx, s_fb);
  s_fb = NULL;
  draw_icon(ctx, x + PAD, y + (H - (int)ARRAY_LENGTH(DROP)) / 2, DROP, ARRAY_LENGTH(DROP), ink);
  s_rain_right = bare ? x + PAD + DROP_W + GAP + bezel_ink_width(BG_SMALL, text) : x + w;
  return true;
}

// The Bluetooth icon (struck through while the phone is disconnected).
static const char *const BT_ICON[] = { "...##....", "...###...", "...####..", "##.##.##.", ".######..", "..####...",
                                    "...##....", "..####...", ".######..", "##.##.##.", "...####..", "...###...",
                                    "...##...." };
#define BT BT_ICON
static bool in_round_rect(int px, int py, int x, int y, int w, int h, int r);
static void draw_bottom_bezel(GContext *ctx) {
  static const char *const HEART[] = {
    "..###...###..", ".#####.#####.", "#############", "#############", "#############",
    ".###########.", "..#########..", "...#######...", "....#####....", ".....###.....", "......#......",
  };
  char hr_text[12];
  if (s_hr > 0) snprintf(hr_text, sizeof(hr_text), "%d", s_hr);
  else snprintf(hr_text, sizeof(hr_text), "--");
  if (!panel_bar()) {
    draw_icon(ctx, 12, BOTTOM_CAP_Y + 1, HEART, ARRAY_LENGTH(HEART), s_col[COL_BADGE]);
    draw_bezel_text(ctx, BAR_BOTTOM, BG_NORMAL, hr_text, 30, 40, GTextAlignmentLeft, s_col[COL_HEART]);
  } else {  // in the status row, on the left (the heart in its colour, unless that's the LCD's)
    // (each in its own colour, or where that's the LCD's, the steps' and weekday's)
    const GColor heart = s_col[COL_BADGE].argb == s_lcd.argb ? s_col[COL_WEEKDAY] : s_col[COL_BADGE];
    const GColor rate = s_col[COL_HEART].argb == s_lcd.argb ? s_col[COL_WEEKDAY] : s_col[COL_HEART];
    const int cap = BEZEL_CAP[BG_NORMAL];
    draw_icon(ctx, STATUS_HEART_X, STATUS_MID - (int)ARRAY_LENGTH(HEART) / 2, HEART, ARRAY_LENGTH(HEART), heart);
    if ((s_fb = graphics_capture_frame_buffer(ctx))) {
      bezel_draw_text_on(BG_NORMAL, hr_text, STATUS_HR_X, STATUS_MID - cap / 2, rate, s_lcd, DENSITY_FULL);
      graphics_release_frame_buffer(ctx, s_fb);
      s_fb = NULL;
    }
  }
  // While rain is possible in the next hour, the chance of rain in the middle (in the status row,
  // 8 px after the heart rate).
  draw_rain_pill(ctx, STATUS_HR_X + (panel_bar() ? bezel_ink_width(BG_NORMAL, hr_text) : bezel_text_width(BG_NORMAL, hr_text)) + 8);
  // Bluetooth on the right, as far in as the heart on the left, only while the phone is not
  // connected (struck through), and in 12-hour time after noon a PM pill before it (or in its
  // place), each in its own colour.
  // With no bottom bar, they're at the status row's right instead, PM right-aligned with the time
  // (the steps scale runs beside) and Bluetooth before it (or Bluetooth right-aligned, with no PM) (in the steps' and weekday's colour where their own colour is the LCD's), the PM pill's letters in the
  // LCD's colour.
  const bool lcd = panel_bar();
  const GColor under = lcd ? s_lcd : s_col[COL_CASE];
  GColor bt_c = s_col[COL_BT], pm = s_col[COL_PM];
  if (lcd && bt_c.argb == s_lcd.argb) bt_c = s_col[COL_WEEKDAY];
  if (lcd && pm.argb == s_lcd.argb) pm = s_col[COL_WEEKDAY];
  const bool pm_time = !is_24h() && s_now.tm_hour >= 12;
  const int cap = BEZEL_CAP[BG_SMALL];
  const int mid = PBL_DISPLAY_HEIGHT - BEZEL_H / 2;  // mid: the bezel's middle row
  const int st_right = s_time_right >= 0 ? s_time_right + 1 : TIME_RIGHT;  // (the time's steady right edge: the steps scale is beside)
  // In the status row, the step count 8 px after the rain (or heart rate): the full count if it
  // fits (the heart rate's size, else the rain's), else the short one (5.2K, 12K); if neither fits,
  // PM is left out; last, the short count without its feet (or, with no room at all, no count).
  static const char *const FEET[] = { ".###.......", "#####......", "#####......", "#####..###.", ".###..#####",
                                      "......#####", ".###..#####", ".###...###.", "...........", ".......###.",
                                      ".......###." };
  enum { FEET_W = 11, FEET_GAP = 3 };
  char full[12], stext[12];
  snprintf(full, sizeof(full), "%d", s_steps < 0 ? 0 : s_steps);
  steps_text(stext, sizeof(stext));
  const char *pick = NULL;
  BezelGroup sg = BG_NORMAL;
  bool feet = true;
  const int s_left = rain_shown() ? s_rain_right + 8 : STATUS_HR_X + bezel_ink_width(BG_NORMAL, hr_text) + 8;
  const char *pm_text = pm_time && !lcd ? "PM" : NULL;  // (integrated: P, beside the battery: draw_corner_indicators)
  for (int mode = 1; lcd && !pick && mode <= 2; mode++) {  // (0: with PM, 1: without, 2: without the feet)
    const char *pt = mode == 0 ? "PM" : NULL;
    const int pxl = pt ? st_right - bezel_text_width(BG_SMALL, pt) - 8 : st_right;
    const int right = pxl - 8;  // (exclusive; Bluetooth is on the row below)
    const char *const tries[2] = { full, stext };
    for (int i = 0; i < 2 && !pick && mode < 2; i++)
      for (int k = 0; k < 2 && !pick; k++) {
        const BezelGroup gg = k ? BG_SMALL : BG_NORMAL;
        if (s_left + FEET_W + FEET_GAP + bezel_ink_width(gg, tries[i]) <= right) pick = tries[i], sg = gg, pm_text = pt;
      }
    if (mode == 2 && s_left + bezel_ink_width(BG_SMALL, stext) <= right) pick = stext, sg = BG_SMALL, feet = false, pm_text = NULL;
  }
  const bool show_pm = pm_text != NULL;
  const int pill_w = show_pm ? bezel_text_width(BG_SMALL, pm_text) + 8 : 0;
  const int pm_lcd_x = st_right - pill_w;  // (the PM pill's left, in the status row)
  // (In the status row's place, Bluetooth goes on a row of its own under it: its ink's right on the
  // time's right edge, centred between the status row's bottom and the time's top.)
  const int bt_x = !lcd ? PBL_DISPLAY_WIDTH - 12 - 9 : st_right - 2 - 10;  // (its strike reaches 10 px right of bt_x)
  const int status_bottom = STATUS_MID - (cap + 6) / 2 + cap + 5;  // (the PM pill's bottom row)
  const int time_top = s_time_top >= 0 ? s_time_top : TIME_Y;
  const int bt_mid = lcd ? status_bottom + 1 + (time_top - status_bottom - 1 - (int)ARRAY_LENGTH(BT)) / 2 + (int)ARRAY_LENGTH(BT) / 2 : mid;
  if (!s_connected) {
    const int top = bt_mid - (int)ARRAY_LENGTH(BT) / 2;
    draw_icon(ctx, bt_x, top, BT, ARRAY_LENGTH(BT), bt_c);
    // The strike: a 2 px diagonal from top left to bottom right, with a 1 px gap around it.
    for (int i = 0; i < (int)ARRAY_LENGTH(BT); i++) {
      const int x = bt_x - 2 + i;
      graphics_context_set_fill_color(ctx, under);
      graphics_fill_rect(ctx, GRect(x - 1, top + i, 4, 1), 0, GCornerNone);
    }
    for (int i = 0; i < (int)ARRAY_LENGTH(BT); i++) {
      graphics_context_set_fill_color(ctx, bt_c);
      graphics_fill_rect(ctx, GRect(bt_x - 2 + i, top + i, 2, 1), 0, GCornerNone);
    }
  }
  if (pick) {
    const GColor ink = s_col[COL_WEEKDAY];
    if (feet) draw_icon(ctx, s_left, STATUS_MID - (int)ARRAY_LENGTH(FEET) / 2, FEET, ARRAY_LENGTH(FEET), ink);
    if ((s_fb = graphics_capture_frame_buffer(ctx))) {
      bezel_draw_text_on(sg, pick, s_left + (feet ? FEET_W + FEET_GAP : 0), STATUS_MID - BEZEL_CAP[sg] / 2, ink, s_lcd, DENSITY_FULL);
      graphics_release_frame_buffer(ctx, s_fb);
      s_fb = NULL;
    }
  }
  if (show_pm) {
    // A pill filled in PM's colour, the letters in the case's, a little before BT.
    const int w = pill_w, h = cap + 6, x = lcd ? pm_lcd_x : s_connected ? bt_x + 9 - w : bt_x - 7 - w, y = (lcd ? STATUS_MID : bt_mid) - h / 2;
    if (!(s_fb = graphics_capture_frame_buffer(ctx))) return;
    for (int yy = y; yy < y + h; yy++) {
      GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, yy);
      for (int xx = x; xx < x + w; xx++) if (in_round_rect(xx, yy, x, y, w, h, 3)) row.data[xx] = pm.argb;
    }
    bezel_draw_text_on(BG_SMALL, pm_text, x + 4, y + 3, under, pm, DENSITY_FULL);
    graphics_release_frame_buffer(ctx, s_fb);
    s_fb = NULL;
  }
}

// Whether (px, py) is inside the rounded rectangle x, y, w, h with corner radius r.
static bool in_round_rect(int px, int py, int x, int y, int w, int h, int r) {
  if (px < x || py < y || px >= x + w || py >= y + h) return false;
  const int cx = px < x + r ? x + r : px >= x + w - r ? x + w - r : px;
  const int cy = py < y + r ? y + r : py >= y + h - r ? y + h - r : py;
  if (cx == px || cy == py) return true;
  const int dx = 2 * px + 1 - 2 * cx, dy = 2 * py + 1 - 2 * cy;  // from the corner's centre, in half pixels
  return dx * dx + dy * dy <= 4 * r * r;
}

// A small 1-bit picture at twice its size, straight into the framebuffer (`density` as draw_label).
static void draw_icon_2x(int x, int y, const char *const *rows, int n, GColor c, int density) {
  for (int r = 0; r < 2 * n; r++) {
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, y + r);
    const char *bits = rows[r / 2];
    for (int k = 0; bits[k / 2]; k++) {
      const int xx = x + k;
      if (bits[k / 2] != '#' || xx < row.min_x || xx > row.max_x) continue;
      if (density >= DENSITY_FULL || BAYER4[(y + r) & 3][xx & 3] < density) row.data[xx] = c.argb;
    }
  }
}

#define BATTERY_GAP 6  // the battery's least distance from the divider (and the screen's edge)
#define BATTERY_PCT_GAP 3  // between the % and the digits under it
#define BATTERY_P_GAP 4  // (no bottom bar) between the P pill and the battery digits under it

// A font glyph's inked columns, from its bitmap's left: [*l, *r], or false if blank.
static bool glyph_ink(FontGroup g, const uint8_t *e, int *l, int *r) {
  const int w = e[1], h = font_height(g), stride = (w * 2 + 7) / 8;
  const uint8_t *bits = s_font + le16(e + 4);
  *l = w, *r = -1;
  for (int row = 0; row < h; row++)
    for (int c = 0; c < w; c++)
      if ((bits[row * stride + (c >> 2)] >> (6 - 2 * (c & 3))) & 3) {
        if (c < *l) *l = c;
        if (c > *r) *r = c;
      }
  return *r >= 0;
}

// The battery's digits at a size (a font group, or the 7-segment digits' width). With `tight`
// (fonts), each glyph's ink 2 px after the last one's, instead of by their advances.
static void draw_battery_digits(const char *text, bool font, FontGroup g, int w, bool tight, int x, int base,
                                GColor ink) {
  if (!font) {
    s_solid_digits = true;
    draw_number(x, base - range_digit_h(w), w, range_digit_h(w), text, ink);
    s_solid_digits = false;
    return;
  }
  int ink_end = 1 << 14;  // the last glyph's ink's right edge (exclusive)
  for (const char *p = text; *p; p++) {
    const uint8_t *e = font_glyph(g, *p);
    if (!e) continue;
    int gl, gr;
    if (tight && ink_end < (1 << 14) && glyph_ink(g, e, &gl, &gr)) x = ink_end + 2 - gl - (int8_t)e[3];
    draw_glyph(g, e, x + (int8_t)e[3], base - font_height(g), ink, DENSITY_FULL);
    if (glyph_ink(g, e, &gl, &gr)) ink_end = x + (int8_t)e[3] + gr + 1;
    x += e[2];
  }
}

// A try-out on the LCD's background in the saved rectangle: the ink's box, wiped again after.
typedef struct { int l, t, r, b; bool any; } InkBox;
static InkBox try_battery(const char *text, bool font, FontGroup g, int w, bool tight, int x, int base, int y0,
                          GColor ink) {
  InkBox k;
  save_rect(y0, false);
  draw_battery_digits(text, font, g, w, tight, x, base, ink);
  k.any = saved_ink(y0, &k.l, &k.t, &k.r, &k.b);
  save_rect(y0, true);
  return k;
}

// The battery's %'s ink left (or with FULL, its left) and its digits' ink top, as last drawn: the
// corner indicators go left of the % and over the digits.
static int s_pct_left = -1, s_batt_top = -1;
static void draw_battery(GContext *ctx) {
  // Right of the low / high / feels-like, under the time: the watch's battery level in big digits
  // like theirs, with a small % over them. Placed by their ink, as drawn (tried out, measured and
  // wiped, then drawn in place): the digits' bottom on the low / high / feels-like digits' bottom
  // row; the digits' and the %'s right edges on the time's; and at least BATTERY_GAP px clear of
  // the divider. The largest size that fits that way (in a font, also with its glyphs set closer,
  // by their ink); if none does (100% in a wide font), the largest that fits further right, still
  // BATTERY_GAP px clear of the screen's edge; failing that, the smallest, set closer, centred in the space.
  const GColor ink = s_col[COL_DATE];
  char text[6];
  snprintf(text, sizeof(text), "%d", s_battery.charge_percent);
  const bool font = font_active();
  if (!(s_fb = graphics_capture_frame_buffer(ctx))) return;
  // (With no bottom bar, the right edge is the steps scale's, the status row's and the screen's
  // margin: on it instead of the time's.)
  const int right = NO_BAR ? STEPS_COL_RIGHT : s_time_ink_right > 0 ? s_time_ink_right - 1 : TIME_RIGHT - 1;
  const int bottom = s_range_ink_bottom > 0 ? s_range_ink_bottom : row3_base(RANGE_DIGIT_H) - 1;
  const int min_left = ROW3_DIV_X + 2 + BATTERY_GAP;
  const int max_right = NO_BAR ? STEPS_COL_RIGHT : LCD_X + LCD_W - 1 - BATTERY_GAP;
  const int y0 = ROW3_LINE_Y;  // the saved rows: the panel's
  const int px = SAVE_X + 2, pbase = y0 + 54;  // where it's tried out (on screen in the panel's rows)
  // The sizes, largest first: the font groups with digits, or the 7-segment widths.
  static const FontGroup GROUPS[] = { FG_RANGE, FG_DATE, FG_WEEKDAY };
  const int sizes = font ? (int)ARRAY_LENGTH(GROUPS) : RANGE_DIGIT_W - 7 + 1;
  int size = -1;
  bool tight = false;
  InkBox k = { 0 };
  for (int pass = 0; pass < 3 && size < 0; pass++) {
    const int room = pass == 0 ? right - min_left : max_right - min_left;
    for (int i = pass == 2 ? sizes - 1 : 0; i < sizes && size < 0; i++) {
      for (int t = 0; t <= (font ? 1 : 0); t++) {
        k = try_battery(text, font, GROUPS[font ? i : 0], RANGE_DIGIT_W - (font ? 0 : i), t, px, pbase, y0, ink);
        if (!k.any) break;
        if (k.r - k.l <= room || (pass == 2 && t == (font ? 1 : 0))) { size = i, tight = t; break; }
      }
    }
  }
  if (size < 0 || !k.any) {
    graphics_release_frame_buffer(ctx, s_fb);
    s_fb = NULL;
    return;
  }
  const int w = RANGE_DIGIT_W - (font ? 0 : size);
  // Too wide even so (100 in a wide font): FULL, in the font's small capitals, instead (no %).
  FontGroup g = GROUPS[font ? size : 0];
  bool full = false;
  if (font && k.r - k.l > max_right - min_left) {
    const InkBox kf = try_battery("FULL", font, FG_LABEL, 0, false, px, pbase, y0, ink);
    if (kf.any && kf.r - kf.l <= max_right - min_left) k = kf, g = FG_LABEL, tight = false, full = true;
  }
  // Right-aligned with the time, or as little further right as it needs. (With no bottom bar: centred
  // in the room 100 fills, between the divider's clearance and the right edge, unless it's 100.)
  const int kw = k.r - k.l;
  const bool centred = NO_BAR && !full && s_battery.charge_percent < 100 && kw <= max_right - min_left;
  const int x_right = centred ? min_left + (max_right - min_left - kw + 1) / 2 + kw
      : right - kw >= min_left ? right : min_left + kw;
  // (Tried again where it goes: dotted digits' dots fall on a grid, so their ink can move a pixel.)
  int fx = px + x_right - k.r, fbase = pbase + bottom - k.b;
  const char *const shown = full ? "FULL" : text;
  // (Until it lands: a dotted digit's dots can jump a pixel with each move.)
  k.t += bottom - k.b;
  for (int tries = 0; tries < 4; tries++) {
    const InkBox k2 = try_battery(shown, font, g, w, tight, fx, fbase, y0, ink);
    if (!k2.any || (k2.r == x_right && k2.b == bottom)) {
      if (k2.any) k = k2;
      break;
    }
    fx += x_right - k2.r > 0 ? 1 : x_right - k2.r < 0 ? -1 : 0;
    fbase += bottom - k2.b > 0 ? 1 : bottom - k2.b < 0 ? -1 : 0;
    if (tries == 0) fx += x_right - k2.r - (x_right - k2.r > 0 ? 1 : x_right - k2.r < 0 ? -1 : 0),
                    fbase += bottom - k2.b - (bottom - k2.b > 0 ? 1 : bottom - k2.b < 0 ? -1 : 0);
    k = k2, k.t += bottom - k2.b;
  }
  int pct_right = k.r;  // (the %'s right edge: the digits')
  if (centred) {
    // Centred by its solid ink as it lands (not unlit segments or a font's faint edges): moved until
    // the room left of it and right of it differ by a pixel at most.
    for (int tries = 0; tries < 3; tries++) {
      int l, t, r, b;
      save_rect(y0, false);
      draw_battery_digits(shown, font, g, w, tight, fx, fbase, ink);
      const bool any = saved_ink_of(y0, &ink, &l, &t, &r, &b);
      save_rect(y0, true);
      if (!any) break;
      pct_right = r;
      const int dx = (min_left + max_right - l - r) / 2;
      if (!dx) break;
      fx += dx;
    }
  }
  draw_battery_digits(shown, font, g, w, tight, fx, fbase, ink);
  if (full) {
    s_pct_left = -1, s_batt_top = k.t;  // (no %: P on the right edge)
    graphics_release_frame_buffer(ctx, s_fb);
    s_fb = NULL;
    return;
  }
  // The %: tried out the same way, then right-aligned with the digits, BATTERY_PCT_GAP px over them
  // (with no bottom bar: on the right edge, centred on the P pill's rows).
  save_rect(y0, false);
  bezel_draw_text_on(BG_SMALL, "%", px, y0 + 2, ink, s_lcd, DENSITY_FULL);
  int pl, pt, pr, pb;
  const bool any = saved_ink_of(y0, &ink, &pl, &pt, &pr, &pb);  // (by its solid ink)
  save_rect(y0, true);
  // (With no bottom bar, on the right edge -- the temperature's and the steps scale's -- whatever
  // the digits' width, with the P pill 4 px left of it.)
  if (NO_BAR) pct_right = STEPS_COL_RIGHT;
  s_pct_left = any ? pct_right - pr + pl : -1, s_batt_top = k.t;
  // (With no bottom bar, the % is centred on the P pill's rows: the pill BATTERY_P_GAP px over the
  // digits, 17 px tall. It stays there in the morning and in 24-hour time.)
  const int pct_bottom = NO_BAR && any ? k.t - BATTERY_P_GAP - 1 - (BEZEL_CAP[BG_SMALL] + 6 - (pb - pt + 1)) / 2
      : k.t - BATTERY_PCT_GAP - 1;
  if (any) bezel_draw_text_on(BG_SMALL, "%", px + pct_right - pr, y0 + 2 + pct_bottom - pb, ink, s_lcd, DENSITY_FULL);
  graphics_release_frame_buffer(ctx, s_fb);
  s_fb = NULL;
}

// With no bottom bar: PM, as a P pill, between the time and the battery: BATTERY_P_GAP px over the
// digits, 4 px left of the % (centred on it; with FULL, no %: on the right edge).
static void draw_corner_indicators(GContext *ctx) {
  if (!panel_bar() || s_batt_top < 0 || is_24h() || s_now.tm_hour < 12) return;
  const int cap = BEZEL_CAP[BG_SMALL], h = cap + 6, w = bezel_text_width(BG_SMALL, "P") + 8;
  const int right = s_pct_left >= 0 ? s_pct_left - 5 : STEPS_COL_RIGHT;  // (inclusive: 4 px clear of the %)
  const int x = right - w + 1, y = s_batt_top - BATTERY_P_GAP - h;
  GColor pm = s_col[COL_PM];
  if (pm.argb == s_lcd.argb) pm = s_col[COL_WEEKDAY];
  if (!(s_fb = graphics_capture_frame_buffer(ctx))) return;
  for (int yy = y; yy < y + h; yy++) {
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, yy);
    for (int xx = x; xx < x + w; xx++) if (in_round_rect(xx, yy, x, y, w, h, 3)) row.data[xx] = pm.argb;
  }
  bezel_draw_text_on(BG_SMALL, "P", x + 4, y + 3, s_lcd, pm, DENSITY_FULL);
  graphics_release_frame_buffer(ctx, s_fb);
  s_fb = NULL;
}

static void canvas_update(Layer *layer, GContext *ctx) {
  // Case frame and LCD window.
  graphics_context_set_fill_color(ctx, s_col[COL_CASE]);
  graphics_fill_rect(ctx, layer_get_bounds(layer), 0, GCornerNone);
  // The LCD window edge: a plain band with solid lines (and the edge matching them). The other
  // styles draw their own edge (draw_lcd_edges) on the case instead, so the band is left out.
  const bool plain_edge = s_settings.edge_style == EDGE_MATCH && s_settings.line_style == LINES_SOLID;
  if (plain_edge) {
    graphics_context_set_fill_color(ctx, s_col[COL_EDGE]);
    graphics_fill_rect(ctx, GRect(LCD_X, LCD_Y - 2, LCD_W, LCD_H + 4), 0, GCornerNone);
  }
  graphics_context_set_fill_color(ctx, s_lcd);
  graphics_fill_rect(ctx, GRect(LCD_X, LCD_Y, LCD_W, LCD_H), 0, GCornerNone);
  // A black LCD (inverted) would melt into a plain black case: mark the panel's edges. (With
  // custom colours the edge is a colour of its own.)
  if (!s_colors.enabled && s_settings.inverted && s_col[COL_CASE].argb == GColorBlackARGB8 && plain_edge) {
    graphics_context_set_fill_color(ctx, GColorDarkGray);
    graphics_fill_rect(ctx, GRect(LCD_X, LCD_Y - 1, LCD_W, 1), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(LCD_X, LCD_Y + LCD_H, LCD_W, 1), 0, GCornerNone);
  }

  s_quiet = quiet_time_is_active();
  s_fb = graphics_capture_frame_buffer(ctx);
  if (!s_fb) return;
  draw_lcd();
  draw_bezel_dots();
  graphics_release_frame_buffer(ctx, s_fb);
  s_fb = NULL;

  // Text goes through the regular text API, so it comes after the framebuffer
  // is released.
  draw_bottom_bezel(ctx);
  draw_battery(ctx);
  draw_corner_indicators(ctx);
}

// ---------------------------------------------------------------------------
// Services

static void request_weather(void) {
  DictionaryIterator *iter;
  if (app_message_outbox_begin(&iter) != APP_MSG_OK) return;
  dict_write_uint8(iter, MESSAGE_KEY_RequestWeather, 1);
  app_message_outbox_send();
}

// Asks the phone for weather only when the phone is connected and the last reading is not
// recent. Each request wakes the phone app for a location fix and a web request.
static void refresh_weather_if_needed(void) {
  if (!s_connected) return;
  // A recent reading is enough, except when the high and low on screen belong to yesterday.
  if (range_valid() && time(NULL) - s_weather.updated < (WEATHER_REFRESH_MIN - 5) * 60) return;
  request_weather();
}

// Once a minute (the hour too, so a whole-hour time zone change redraws at once).
static void tick_handler(struct tm *now, TimeUnits changed) {
  s_now = *now;
  if (night_now() != s_night) apply_theme();  // sunset or sunrise
  update_steps();
  if (now->tm_min % WEATHER_REFRESH_MIN == 0) refresh_weather_if_needed();
  layer_mark_dirty(s_canvas);
}

static void battery_handler(BatteryChargeState state) {
  s_battery = state;
  layer_mark_dirty(s_canvas);
}

static void play_vibe(uint8_t pattern) {
  static const uint32_t TRIPLE[] = { 150, 100, 150, 100, 150 };
  static const uint32_t HEARTBEAT[] = { 80, 120, 200 };
  static const uint32_t SOS[] = { 100, 100, 100, 100, 100, 300, 300, 100, 300, 100, 300, 300,
                                  100, 100, 100, 100, 100 };
  switch (pattern) {
    case VIBE_SHORT:  vibes_short_pulse(); break;
    case VIBE_LONG:   vibes_long_pulse(); break;
    case VIBE_DOUBLE: vibes_double_pulse(); break;
    case VIBE_TRIPLE:
      vibes_enqueue_custom_pattern(
          (VibePattern){ .durations = TRIPLE, .num_segments = ARRAY_LENGTH(TRIPLE) });
      break;
    case VIBE_HEARTBEAT:
      vibes_enqueue_custom_pattern(
          (VibePattern){ .durations = HEARTBEAT, .num_segments = ARRAY_LENGTH(HEARTBEAT) });
      break;
    case VIBE_SOS:
      vibes_enqueue_custom_pattern((VibePattern){ .durations = SOS, .num_segments = ARRAY_LENGTH(SOS) });
      break;
    default: break;
  }
}

static void connection_handler(bool connected) {
  if (connected != s_connected && !quiet_time_is_active()) {
    play_vibe(connected ? s_settings.vibe_connect : s_settings.vibe_disconnect);
  }
  const bool changed = connected != s_connected;
  s_connected = connected;
  if (!changed) return;  // nothing visible changes
  layer_mark_dirty(s_canvas);
  if (connected) refresh_weather_if_needed();
}

#if defined(PBL_HEALTH)
static void health_handler(HealthEventType event, void *context) {
  if (event != HealthEventHeartRateUpdate) return;
  const int before = s_hr;
  update_heart_rate();
  if (s_hr != before) layer_mark_dirty(s_canvas);
}
#endif


// Reads a preset colour such as "FFA020" into *rgb. Returns false, leaving *rgb
// alone, unless it is exactly six hex digits.
static bool parse_hex(const char *hex, uint32_t *rgb) {
  uint32_t value = 0;
  int digits = 0;
  for (; *hex; hex++, digits++) {
    char ch = *hex;
    int d = (ch >= '0' && ch <= '9') ? ch - '0'
          : (ch >= 'A' && ch <= 'F') ? ch - 'A' + 10
          : (ch >= 'a' && ch <= 'f') ? ch - 'a' + 10 : -1;
    if (d < 0) return false;
    value = (value << 4) | d;
  }
  if (digits != 6) return false;
  *rgb = value;
  return true;
}


static int tuple_int(Tuple *t) {
  if (t->type == TUPLE_CSTRING) return atoi(t->value->cstring);
  return (int)t->value->int32;
}

// A digit style by its name on the settings page ("segment", "dotted", ...).
static uint8_t parse_digit_style(const char *name) {
  static const struct { const char *name; uint8_t style; } STYLES[] = {
    { "dotted", DIGITS_DOTTED }, { "hollow", DIGITS_HOLLOW }, { "iceberg", DIGITS_ICEBERG },
    { "light", DIGITS_MODERN_LIGHT }, { "bold", DIGITS_MODERN_BOLD }, { "matrix", DIGITS_MATRIX },
    { "matrixdot", DIGITS_MATRIX_DOTTED }, { "classicbold", DIGITS_CLASSIC_BOLD }, { "bebas", DIGITS_BEBAS },
    { "quantico", DIGITS_QUANTICO }, { "teko", DIGITS_TEKO }, { "orbitron", DIGITS_ORBITRON }, { "squada", DIGITS_SQUADA },
    { "blocky", DIGITS_BLOCKY },
  };
  for (unsigned i = 0; i < ARRAY_LENGTH(STYLES); i++) {
    if (strcmp(name, STYLES[i].name) == 0) return STYLES[i].style;
  }
  return DIGITS_SEGMENT;
}

static void inbox_handler(DictionaryIterator *iter, void *context) {
  Tuple *t;
  bool settings_changed = false;
  bool colors_changed = false;

  if ((t = dict_find(iter, MESSAGE_KEY_Temp))) {
    const int16_t temp = (int16_t)tuple_int(t);
    const time_t now = time(NULL);
    Tuple *lo = dict_find(iter, MESSAGE_KEY_TempMin), *hi = dict_find(iter, MESSAGE_KEY_TempMax);
    const bool has_range = lo && hi;
    const int16_t temp_min = has_range ? (int16_t)tuple_int(lo) : 0;
    const int16_t temp_max = has_range ? (int16_t)tuple_int(hi) : 0;
    // A new day's high and low must be saved too, even if nothing else changed.
    // (localtime() returns one shared buffer, so the two days are read one at a time.)
    const time_t before = s_weather.updated;
    const int day_before = before == 0 ? -1 : localtime(&before)->tm_yday;
    const bool new_day = day_before != localtime(&now)->tm_yday;
    bool changed = temp != s_weather.temp || has_range != s_weather.has_range ||
                   temp_min != s_weather.temp_min || temp_max != s_weather.temp_max || new_day;
    // The weather layout's picture, and the sunrises and sunsets (Unix times).
    if ((t = dict_find(iter, MESSAGE_KEY_Condition))) {
      const int c = tuple_int(t);
      const uint8_t condition = c > WX_NONE && c < WX_COUNT ? c : WX_NONE;
      changed |= condition != s_weather.condition;
      s_weather.condition = condition;
    }
    const uint32_t sun_keys[4] = { MESSAGE_KEY_Sunrise, MESSAGE_KEY_Sunset, MESSAGE_KEY_Sunrise2, MESSAGE_KEY_Sunset2 };
    for (int i = 0; i < 4; i++) {
      if (!(t = dict_find(iter, sun_keys[i]))) continue;
      changed |= (time_t)tuple_int(t) != s_weather.sun[i];
      s_weather.sun[i] = (time_t)tuple_int(t);
    }
    Tuple *feels = dict_find(iter, MESSAGE_KEY_FeelsLike);  // tenths of a degree Celsius
    const uint8_t has_feels = feels ? 1 : 0;
    const int16_t feels_value = feels ? (int16_t)tuple_int(feels) : 0;
    changed |= has_feels != s_weather.has_feels || feels_value != s_weather.feels;
    s_weather.has_feels = has_feels;
    s_weather.feels = feels_value;
    if ((t = dict_find(iter, MESSAGE_KEY_Rain))) {  // the chance of rain in the next hour, percent
      const int v = tuple_int(t);
      const uint8_t rain = v >= 0 && v <= 100 ? v + 1 : 0;
      changed |= rain != s_weather.rain;
      s_weather.rain = rain;
    }
    s_weather.temp = temp;
    s_weather.temp_min = temp_min;
    s_weather.temp_max = temp_max;
    s_weather.has_range = has_range ? 1 : 0;
    s_weather.updated = now;
    // Flash writes cost energy: save when the value changed, otherwise about hourly (the
    // saved timestamp only has to be good enough for the 3 hour "too old" limit).
    if (changed || now - s_weather_saved >= 60 * 60) {
      persist_write_data(WEATHER_KEY, &s_weather, sizeof(s_weather));
      s_weather_saved = now;
    }
  }
  // Time & date
  if ((t = dict_find(iter, MESSAGE_KEY_TimeFormat))) {
    const char *f = t->value->cstring;
    s_settings.time_format = strcmp(f, "12") == 0 ? FORMAT_12H : strcmp(f, "24") == 0 ? FORMAT_24H : FORMAT_AUTO;
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_EdgeStyle))) {
    const char *v = t->value->cstring;
    s_settings.edge_style = strcmp(v, "tab") == 0 ? EDGE_TAB : strcmp(v, "notched") == 0 ? EDGE_NOTCHED : EDGE_MATCH;
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_RangeMarks))) {
    const char *v = t->value->cstring;
    s_settings.range_marks = strcmp(v, "triangles") == 0 ? MARKS_TRIANGLES : strcmp(v, "lohi") == 0 ? MARKS_LOHI
        : MARKS_TALL;
    settings_changed = true;
  }

  if ((t = dict_find(iter, MESSAGE_KEY_TimeZero12))) {
    s_settings.pm_in_box = tuple_int(t) != 0;
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_TimeZero))) {
    s_settings.hour_no_zero = tuple_int(t) == 0;
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_TempUnit))) {
    const char *u = t->value->cstring;
    s_settings.temp_unit = strcmp(u, "C") == 0 ? UNIT_C : strcmp(u, "F") == 0 ? UNIT_F : UNIT_AUTO;
    settings_changed = true;
  }
  // Top bezel




  // Bottom bezel

  // Appearance
  if ((t = dict_find(iter, MESSAGE_KEY_DigitStyle))) {
    s_settings.digit_style = parse_digit_style(t->value->cstring);
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_StepsGoal))) {
    const int v = atoi(t->value->cstring);
    s_settings.steps_goal = v >= 1000 && v <= 50000 ? v : 0;
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_NightDigits))) {  // "day", or a style (not a dotted one)
    const char *v = t->value->cstring;
    const int style = parse_digit_style(v);
    s_settings.night_digits = strcmp(v, "day") == 0 || dotted_style(style) ? 0 : style + 1;
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_LineStyle))) {
    const char *l = t->value->cstring;
    s_settings.line_style = strcmp(l, "segmented") == 0 ? LINES_SEGMENTED : strcmp(l, "ruler") == 0 ? LINES_RULER
        : strcmp(l, "brackets") == 0 ? LINES_BRACKETS : LINES_HUD;
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_CaseColor))) {
    // "black", "darkgray", "silver", "white", or "custom" (colour in CaseCustom); dark gray and white
    // are kept as custom colours (set after CaseCustom, below)
    const char *c = t->value->cstring;
    s_settings.silver = strcmp(c, "silver") == 0;
    s_settings.case_custom = strcmp(c, "custom") == 0 || strcmp(c, "darkgray") == 0 || strcmp(c, "white") == 0;
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_CaseCustom))) {
    s_settings.case_argb = GColorFromHEX(tuple_int(t) & 0xFFFFFF).argb;  // 0xRRGGBB from the picker
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_CaseColor))) {
    if (strcmp(t->value->cstring, "darkgray") == 0) s_settings.case_argb = GColorDarkGray.argb;
    else if (strcmp(t->value->cstring, "white") == 0) s_settings.case_argb = GColorWhite.argb;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_Inverted))) {
    s_settings.inverted = tuple_int(t);
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_WeatherPanel))) {
    const char *v = t->value->cstring;
    s_settings.weather_panel = strcmp(v, "shaded") == 0 ? PANEL_SHADED : strcmp(v, "dots") == 0 ? PANEL_DOTS
        : strcmp(v, "bar") == 0 ? PANEL_BAR : PANEL_PLAIN;
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_BottomBar))) {
    s_settings.bottom_dots = strcmp(t->value->cstring, "dots") == 0;
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_LcdBackground))) {
    s_settings.lcd_dots = strcmp(t->value->cstring, "dots") == 0;
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_ShowRain))) {
    s_settings.show_rain = tuple_int(t) ? 1 : 0;
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_NightMode))) {
    s_settings.night_mode = tuple_int(t) ? 1 : 0;
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_Ghosts))) {
    s_settings.ghosts = tuple_int(t);
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_BacklightColor))) {
    // "system", "custom" (colour in BacklightCustom), or a hex colour such as "FFA020".
    const char *choice = t->value->cstring;
    uint32_t rgb;
    if (strcmp(choice, "system") == 0) s_settings.backlight = BACKLIGHT_SYSTEM;
    else if (strcmp(choice, "custom") == 0) s_settings.backlight = BACKLIGHT_CUSTOM;
    else if (parse_hex(choice, &rgb)) s_settings.backlight = rgb;
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_BacklightCustom))) {
    s_settings.backlight_custom = (uint32_t)tuple_int(t) & 0xFFFFFF;  // 0xRRGGBB from the picker
    settings_changed = true;
  }
  // Alerts
  if ((t = dict_find(iter, MESSAGE_KEY_VibeDisconnect))) {
    int v = tuple_int(t);
    s_settings.vibe_disconnect = (v >= 0 && v < VIBE_COUNT) ? v : VIBE_NONE;
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_VibeConnect))) {
    int v = tuple_int(t);
    s_settings.vibe_connect = (v >= 0 && v < VIBE_COUNT) ? v : VIBE_NONE;
    settings_changed = true;
  }

  // Custom colors (the picker sends 0xRRGGBB; the display keeps the nearest of its 64 colours)
  if ((t = dict_find(iter, MESSAGE_KEY_CustomColors))) {
    s_colors.enabled = tuple_int(t) ? 1 : 0;
    colors_changed = true;
  }
  for (int i = 0; i < COL_COUNT; i++) {
    if ((t = dict_find(iter, color_key(i)))) {
      s_colors.argb[i] = GColorFromHEX(tuple_int(t) & 0xFFFFFF).argb;
      colors_changed = true;
    }
  }
  if (colors_changed) {
    persist_write_data(COLORS_KEY, &s_colors, sizeof(s_colors));
    settings_changed = true;
  }

  if (settings_changed) {
    persist_write_data(SETTINGS_KEY, &s_settings, sizeof(s_settings));
    apply_theme();
    apply_backlight();
    update_steps();
    refresh_weather_if_needed();
  }
  layer_mark_dirty(s_canvas);
}

// ---------------------------------------------------------------------------
// Lifecycle

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_canvas = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_canvas, canvas_update);
  layer_add_child(root, s_canvas);
}

static void window_unload(Window *window) {
  layer_destroy(s_canvas);
}

static void init(void) {
  s_settings = (Settings){
    .ghosts = true,
    .backlight = BACKLIGHT_SYSTEM,
    .vibe_disconnect = VIBE_DOUBLE,
    .vibe_connect = VIBE_SHORT,
    .show_rain = 1,
  };
  if (persist_exists(SETTINGS_KEY)) {
    persist_read_data(SETTINGS_KEY, &s_settings, sizeof(s_settings));
  } else if (persist_get_size(SETTINGS_KEY_SHARED) == (int)offsetof(Settings, unused_weather_box)) {  // its size then
    // Saved by the build that put Settings under the colours' key: moved to its own key. (The
    // colours it overwrote are lost; they come back with the next Save on the settings page.)
    persist_read_data(SETTINGS_KEY_SHARED, &s_settings, sizeof(s_settings));
    persist_write_data(SETTINGS_KEY, &s_settings, sizeof(s_settings));
  }
  if (s_settings.digit_style >= DIGITS_COUNT) s_settings.digit_style = DIGITS_SEGMENT;
  if (s_settings.line_style >= LINES_COUNT || s_settings.line_style == LINES_SOLID) s_settings.line_style = LINES_HUD;
  if (s_settings.edge_style >= EDGE_COUNT) s_settings.edge_style = EDGE_MATCH;
  if (s_settings.range_marks >= MARKS_COUNT) s_settings.range_marks = MARKS_TALL;
  if (s_settings.case_custom > 1) s_settings.case_custom = 0;
  if (s_settings.lcd_dots > 1) s_settings.lcd_dots = 0;
  if (s_settings.weather_panel >= PANEL_COUNT) s_settings.weather_panel = PANEL_PLAIN;
  if (s_settings.bottom_dots > 1) s_settings.bottom_dots = 0;
  if (s_settings.panel_grain > 1) s_settings.panel_grain = 0;
  if (s_settings.night_mode > 1) s_settings.night_mode = 0;
  if (s_settings.show_rain > 1) s_settings.show_rain = 1;
  if (s_settings.night_digits > DIGITS_COUNT || (s_settings.night_digits && dotted_style(s_settings.night_digits - 1))) {
    s_settings.night_digits = 0;
  }
  s_bezel_font = load_font(RESOURCE_ID_FONT_BEZEL, BG_COUNT);
  persist_read_data(WEATHER_KEY, &s_weather, sizeof(s_weather));
  if (s_weather.has_range > 1) s_weather.has_range = 0;
  if (s_weather.condition >= WX_COUNT) s_weather.condition = WX_NONE;
  if (s_weather.rain > 101) s_weather.rain = 0;
  if (s_weather.has_feels > 1) s_weather.has_feels = 0;
  s_colors.enabled = 0;
  memcpy(s_colors.argb, COLOR_DEFAULTS, sizeof(s_colors.argb));
  // (Only data of the colours' own size: the key once held Settings by mistake.)
  if (persist_get_size(COLORS_KEY) == (int)sizeof(s_colors)) persist_read_data(COLORS_KEY, &s_colors, sizeof(s_colors));
  if (s_colors.enabled > 1) s_colors.enabled = 0;
  apply_theme();
  apply_backlight();

  time_t now = time(NULL);
  s_now = *localtime(&now);
  s_battery = battery_state_service_peek();
  s_connected = connection_service_peek_pebble_app_connection();
  update_steps();

  s_window = window_create();
  window_set_window_handlers(s_window, (WindowHandlers){ .load = window_load, .unload = window_unload });
  window_stack_push(s_window, true);

  tick_timer_service_subscribe(MINUTE_UNIT | HOUR_UNIT, tick_handler);
  battery_state_service_subscribe(battery_handler);
  connection_service_subscribe(
      (ConnectionHandlers){ .pebble_app_connection_handler = connection_handler });
#if defined(PBL_HEALTH)
  update_heart_rate();
  health_service_events_subscribe(health_handler, NULL);
#endif

  app_message_register_inbox_received(inbox_handler);
  // The inbox must hold a full settings Save: about 230 bytes with plain text and over 400
  // with emoji in the three custom texts, plus 11 bytes for each of the 24 colour settings.
  // The outbox only ever carries the one-byte weather request.
  app_message_open(1024, dict_calc_buffer_size(1, sizeof(uint8_t)));
}

static void deinit(void) {
  tick_timer_service_unsubscribe();
  battery_state_service_unsubscribe();
  connection_service_unsubscribe();
#if defined(PBL_HEALTH)
  health_service_events_unsubscribe();
#endif
  window_destroy(s_window);
  if (s_font) free(s_font);
  if (s_bezel_font) free(s_bezel_font);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
