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
       DIGITS_COUNT };
// Divider line styles.
enum { LINES_SOLID = 0, LINES_SEGMENTED = 1, LINES_RULER = 2, LINES_BRACKETS = 3, LINES_HUD = 4, LINES_COUNT };

// The LCD window's top and bottom edges: like the dividers, or a style of their own.
enum { EDGE_MATCH = 0, EDGE_TAB = 1, EDGE_NOTCHED = 2, EDGE_COUNT };

// What marks today's low and high: fading chevrons (MARKS_TALL), triangles, or LO / HI.
enum { MARKS_TALL = 0, MARKS_TRIANGLES = 1, MARKS_LOHI = 2, MARKS_COUNT };

// Indicator styles: a pill per indicator, only the active ones, or icons.
enum { IND_PILLS = 0, IND_ACTIVE = 1, IND_ICONS = 2, IND_COUNT };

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
  bool show_battery;           // top-left: battery level, else top_left
  char top_left[20];           // top-left text when the battery level is off, upper-cased
  bool show_steps;             // top-right: step count, else top_right
  char top_right[20];          // top-right text when the step count is off, upper-cased
  // Bottom bezel
  char bezel_label[16];        // printed on the bottom bezel, upper-cased
  // Appearance
  bool silver;                 // silver case instead of black (unless case_custom)
  bool inverted;               // light digits on a dark LCD
  uint8_t digit_style;         // DIGITS_SEGMENT, or one of the pre-rendered fonts
  uint8_t line_style;          // LINES_SOLID, ... (the dividers in the bottom part of the LCD)
  uint8_t edge_style;          // EDGE_MATCH (the divider style's edge) or one of the window edge styles
  uint8_t indicator_style;     // IND_PILLS, IND_ACTIVE or IND_ICONS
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
  COL_CASE, COL_TOP_LEFT, COL_TOP_RIGHT, COL_BADGE, COL_HEART, COL_LABEL,  // case and what is printed on it
  COL_EDGE, COL_LCD, COL_UNLIT,                                            // the LCD window
  COL_WEEKDAY, COL_FRAME, COL_BT, COL_CHG, COL_SIG, COL_MUTE,              // top row (COL_FRAME, COL_CHG, COL_SIG, COL_MUTE: unused)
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
  [COL_TOP_LEFT] = GColorWhiteARGB8, [COL_TOP_RIGHT] = GColorWhiteARGB8,
  [COL_BADGE] = GColorWhiteARGB8, [COL_HEART] = GColorWhiteARGB8, [COL_LABEL] = GColorWhiteARGB8,
  [COL_EDGE] = GColorBlackARGB8, [COL_LCD] = GColorWhiteARGB8, [COL_UNLIT] = GColorLightGrayARGB8,
  [COL_WEEKDAY] = GColorBlackARGB8, [COL_FRAME] = GColorBlackARGB8, [COL_BT] = GColorBlackARGB8,
  [COL_CHG] = GColorBlackARGB8, [COL_SIG] = GColorBlackARGB8, [COL_MUTE] = GColorBlackARGB8,
  [COL_HOURS] = GColorBlackARGB8, [COL_COLON] = GColorBlackARGB8, [COL_MINUTES] = GColorBlackARGB8,
  [COL_PM] = GColorBlackARGB8,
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
static bool dotted_style(int st) { return st == DIGITS_DOTTED || st == DIGITS_MATRIX || st == DIGITS_MATRIX_DOTTED; }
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
static int s_label_off_density;      // dot density of inactive indicator labels (drawn in s_ghost)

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
// Inactive indicator labels are solid, except when inverted: dark gray is the
// darkest shade the display has, so they are drawn as dots instead.
#define LABEL_OFF_DENSITY_INVERTED 8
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
#define MASK_H 72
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
static void draw_matrix(int x, int y, const char *bits, int cols, int rows, int px, int py, int dot_w,
                        int dot_h, GColor ink) {
  for (int r = 0; r < rows; r++) {
    for (int c = 0; c < cols; c++) {
      bool lit = bits && bits[r * cols + c] == '#';
      if (!lit && !s_settings.ghosts) continue;
      fill(x + c * px, y + r * py, dot_w, dot_h, lit ? ink : s_ghost, !lit);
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
_Static_assert(sizeof(".###.#...##...##...##...##...#.###.") == 36, "5x7 glyphs are 35 dots");

// A 5x7 digit filling the box (dots about two thirds of their spacing wide, nearly as tall as it);
// unlit dots as ghosts unless `ghosts` is false.
static void draw_matrix_digit(int x, int y, int w, int h, int value, GColor ink, bool ghosts) {
  const char *bits = (value >= 0 && value <= DIGIT_MINUS) ? MATRIX_DIGITS[value] : NULL;
  const int px = w / 5, py = h / 7, dw = px - (px >= 6 ? 2 : 1), dh = py - (py >= 8 ? 2 : 1);
  x += (w - (5 * px - (px - dw))) / 2;
  y += (h - (7 * py - (py - dh))) / 2;
  if (ghosts) {
    draw_matrix(x, y, bits, 5, 7, px, py, dw, dh, ink);
    return;
  }
  for (int i = 0; bits && i < 35; i++) {
    if (bits[i] == '#') fill(x + i % 5 * px, y + i / 5 * py, dw, dh, ink, false);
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
  return st == DIGITS_MATRIX || st == DIGITS_MATRIX_DOTTED || st == DIGITS_DOTTED;
}

// Sets what draw_digit draws in an area, by digit style.
static void use_digits(DigitArea area) {
  const int st = digit_style();
  s_matrix = st == DIGITS_MATRIX || (st == DIGITS_MATRIX_DOTTED && area != AREA_TIME);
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
  const int py = h / 7, dh = py - (py >= 8 ? 2 : 1);
  y += (h - (7 * py - (py - dh))) / 2;
  if (one) draw_matrix(x, y, ONE, 3, 7, px, py, px - 1, dh, ink);
  else draw_matrix(x, y + 3 * py, "###", 3, 1, px, py, px - 1, dh, ink);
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
// gray case, with red minutes and heart, dark gray lines and window edge and a light blue BT.
static void use_night_colors(void) {
  for (int i = 0; i < COL_COUNT; i++) s_col[i] = GColorBlack;
  s_col[COL_CASE] = GColorLightGray;
  s_col[COL_LCD] = GColorWhite;
  s_col[COL_MINUTES] = GColorFromHEX(0xFF0000);
  s_col[COL_UNLIT] = GColorWhite;  // no unlit segments or faint labels at night
  s_col[COL_BADGE] = GColorFromHEX(0xFF0000);
  s_col[COL_EDGE] = s_col[COL_RULES] = GColorDarkGray;
  s_col[COL_BT] = GColorFromHEX(0x55AAFF);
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
    s_col[COL_TOP_LEFT] = s_col[COL_TOP_RIGHT] = s_col[COL_BADGE] = frame_text;
    s_col[COL_HEART] = s_col[COL_LABEL] = frame_text;
    s_col[COL_EDGE] = GColorBlack;
    s_col[COL_LCD] = inv ? GColorBlack : GColorWhite;
    s_col[COL_UNLIT] = inv ? GColorDarkGray : GColorLightGray;
  }
  if (s_night) use_night_colors();  // instead of all of the above
  s_lcd = s_col[COL_LCD];
  s_ghost = s_col[COL_UNLIT];

  // Light dots on a dark LCD look brighter than dark dots on a light one, so the unlit
  // segments are sparser there. Inactive indicator labels are solid on a light LCD, dotted on
  // a dark one (dark gray is the darkest shade there is, so dots make it dimmer).
  const bool dark = is_dark(s_lcd);
  s_ghost_density = dark ? GHOST_DENSITY_INVERTED : GHOST_DENSITY;
  s_label_off_density = dark ? LABEL_OFF_DENSITY_INVERTED : DENSITY_FULL;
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
#define LCD_H 204
#define BEZEL_H 22
_Static_assert(LCD_Y + LCD_H + 2 + BEZEL_H == PBL_DISPLAY_HEIGHT, "the LCD and the bezel don't fill the screen");

// Row 1: weekday and day of the month (left) and the weather (right), in the rows
// BOX_TOP..BOX_BOTTOM (the weather reaching a little lower).
#define WEEKDAY_Y 10
#define BOX_TOP 10      // the row's top (= weekday top)
#define BOX_BOTTOM 38   // and bottom (= weekday bottom)
#define WX_H 34         // the weather's height, from BOX_TOP
#define LABEL_H 10      // indicator label height in rows

// Row 2: the time.
// Proportions measured on the W-221H: the time is ~41% of the LCD height and sits
// just above the rule, and its digits are spread across nearly the whole width: the first digit's box starts about
// 4px from the edge. (The original's PM marker, in the empty left part of that box, is an
// indicator here.)
#define TIME_Y 60
#define TIME_W 35
#define TIME_H 84
#define STEPS_W 15      // the steps column, left of the time

// Row 3: today's low and high (left) and the indicators (right), under a 2px rule.
#define ROW3_LINE_Y 156
#define ROW3_DIV_X 161  // vertical divider between the low / high / feels-like box and the indicators' box

// Bezels: the top of the bezel font's capitals at its full size in each bezel, where the icons
// line up.
#define TOP_CAP_Y ((BEZEL_H - 13) / 2)                                      // 13 px capitals
#define BOTTOM_CAP_Y (PBL_DISPLAY_HEIGHT - BEZEL_H + (BEZEL_H - 13) / 2)
#define TOP_RIGHT_MAX 104  // widest the top-right bezel text may be

static const char *const DAYS[] = { "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT" };

static void draw_text(GContext *ctx, const char *text, GRect box, GTextAlignment align, GColor color) {
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, text, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD), box,
                     GTextOverflowModeTrailingEllipsis, align, NULL);
}

// A bezel text is drawn in the bezel font when it has all the text's characters, at the size its
// bezel chose (see draw_top_bezel and draw_bottom_bezel), cut with "..." if it still doesn't fit
// its box. Otherwise it is drawn in the system font (Gothic 18 bold), which cuts it the same way.
typedef enum { BAR_TOP, BAR_BOTTOM } Bezel;

// Whether a text fits `w` px at size `g` (a system-font text always counts: it is cut anyway).
static bool bezel_fits(BezelGroup g, const char *text, int w) {
  return !bezel_font_has(g, text) || bezel_text_width(g, text) <= w;
}

// The width a bezel text takes (at most `w`), in whichever font it is drawn in.
static int bezel_width(BezelGroup g, const char *text, int w) {
  if (bezel_font_has(g, text)) {
    const int tw = bezel_text_width(g, text);
    return tw < w ? tw : w;
  }
  return graphics_text_layout_get_content_size(text, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD), GRect(0, 0, w, 30),
                                               GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft).w;
}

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

// Draws a label so it fits its indicator-box cell. The text is drawn in the
// bold font with its ink starting on the cell's top row, then re-sampled in
// the framebuffer (nearest-neighbour, so edges stay crisp), one letter at a time,
// vertically to `height` rows by dropping rows from inside each letter (see row_to_drop),
// so horizontal bars keep their thickness, and drawn with the ordered dither at `density`
// (out of DENSITY_FULL). The result is centred in `cell` (or right-aligned); only the
// cell's interior is touched.
#define FIT_MAX_W 42  // the widest label cell ("active only") is 42 px,
#define FIT_MAX_H 12  // and none is taller than 12 rows
#define FIT_MAX_LETTERS 8
#define BAR_RUN 4  // a horizontal run of this many ink pixels makes a row part of a bar

typedef uint8_t FitRows[FIT_MAX_H][FIT_MAX_W];

// The longest horizontal run of ink in one row of a letter (columns x0..x1).
static int longest_run(const FitRows buf, int y, int x0, int x1) {
  int best = 0, run = 0;
  for (int x = x0; x <= x1; x++) {
    run = buf[y][x] ? run + 1 : 0;
    if (run > best) best = run;
  }
  return best;
}

// Which of a letter's `n` rows (rows[] holds their indices into buf) to drop when it
// is one row too tall. Never the first or last row, and rows that belong to a
// horizontal bar are avoided (dropping one would thin the bar to 1px while the
// letter's other bars stay 2px). Among the rest, the row most like its neighbour
// wins, then the one nearest the middle of the letter, where a letter is usually
// just vertical strokes.
static int row_to_drop(const FitRows buf, const int *rows, int n, int x0, int x1) {
  int best = n / 2, best_cost = 1 << 30;
  for (int i = 1; i < n - 1; i++) {
    int up = 0, down = 0;
    for (int x = x0; x <= x1; x++) {
      up += buf[rows[i]][x] != buf[rows[i - 1]][x];
      down += buf[rows[i]][x] != buf[rows[i + 1]][x];
    }
    int like = up < down ? up : down;  // differences from the most similar neighbour
    int bar = longest_run(buf, rows[i], x0, x1) >= BAR_RUN ? 1000 : 0;
    int middle = abs(2 * i - (n - 1));
    int cost = bar + like * 10 + middle;
    if (cost < best_cost) { best_cost = cost; best = i; }
  }
  return best;
}

static void draw_fitted_text(GContext *ctx, const char *text, GRect cell, int height, GColor color,
                             int density, int align) {
  if (color.argb == s_lcd.argb) return;  // invisible, and the ink could not be told from the LCD
  // Gothic 18 bold capitals start 7px below the text box's top.
  GRect box = GRect(cell.origin.x - 1, cell.origin.y - 7, cell.size.w + 2, 22);
  draw_text(ctx, text, box, GTextAlignmentCenter, color);
  GBitmap *fb = graphics_capture_frame_buffer(ctx);
  if (!fb) return;
  int x0 = cell.origin.x, x1 = x0 + cell.size.w - 1;
  int y0 = cell.origin.y, y1 = y0 + cell.size.h - 1;

  // Ink bounding box inside the cell.
  int ix0 = x1, ix1 = x0, iy0 = y1, iy1 = y0;
  for (int y = y0; y <= y1; y++) {
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(fb, y);
    for (int x = x0; x <= x1; x++) {
      if (row.data[x] != color.argb) continue;
      if (x < ix0) ix0 = x;
      if (x > ix1) ix1 = x;
      if (y < iy0) iy0 = y;
      if (y > iy1) iy1 = y;
    }
  }
  int w = ix1 - ix0 + 1, h = iy1 - iy0 + 1;
  if (w <= 0 || h <= 0 || w > FIT_MAX_W || h > FIT_MAX_H) {
    graphics_release_frame_buffer(ctx, fb);
    return;
  }
  static FitRows buf, out;
  for (int y = 0; y < h; y++) {
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(fb, iy0 + y);
    for (int x = 0; x < w; x++) {
      buf[y][x] = row.data[ix0 + x] == color.argb;  // 1 = ink
      row.data[ix0 + x] = s_lcd.argb;
    }
  }

  // Re-sample one letter (a run of columns with ink) at a time into `out`.
  int rows_out = h > height ? height : h;
  int kept = 0, letter = 0, prev_end = 0;
  for (int x = 0; x < w && letter < FIT_MAX_LETTERS;) {
    bool ink = false;
    for (int y = 0; y < h; y++) ink |= buf[y][x];
    if (!ink) { x++; continue; }
    int start = x;
    for (; x < w; x++) {
      bool col = false;
      for (int y = 0; y < h; y++) col |= buf[y][x];
      if (!col) break;
    }
    int len = x - start, last = x - 1;

    // Vertical: drop rows from this letter until it fits.
    int rows[FIT_MAX_H], n = h;
    for (int i = 0; i < h; i++) rows[i] = i;
    while (n > height) {
      int drop = row_to_drop(buf, rows, n, start, last);
      for (int i = drop; i < n - 1; i++) rows[i] = rows[i + 1];
      n--;
    }

    // Horizontal: the letter's width and the text's own spacing are kept.
    const int gap = kept > 0 ? start - prev_end - 1 : 0;
    if (kept + gap + len > FIT_MAX_W) break;
    for (int y = 0; y < rows_out; y++) {
      for (int i = 0; i < gap; i++) out[y][kept + i] = 0;
      for (int i = 0; i < len; i++) out[y][kept + gap + i] = buf[rows[y]][start + i];
    }
    kept += gap + len;
    prev_end = last;
    letter++;
  }

  int ox = align == ALIGN_RIGHT ? x1 + 1 - kept : align == ALIGN_LEFT ? x0 : (x0 + x1 + 1) / 2 - kept / 2, oy = y0 + (cell.size.h - rows_out) / 2;
  for (int y = 0; y < rows_out; y++) {
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(fb, oy + y);
    for (int i = 0; i < kept; i++) {
      bool lit = out[y][i] && BAYER4[(oy + y) & 3][(ox + i) & 3] < density;
      row.data[ox + i] = lit ? color.argb : s_lcd.argb;
    }
  }
  graphics_release_frame_buffer(ctx, fb);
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

// The top row's left: the step count in the top-left corner, the weekday after it.
#define STEPS_X 3
int s_layout_variant;  // PREVIEW ONLY: 0, the step count in the top row; 1, above the scale; 2, on its side above it
static int weekday_x(void) {
  if (s_layout_variant == 3) return 3 + BEZEL_CAP[BG_NORMAL] + 5;  // after the count on its side
  if (s_layout_variant) return 6;
  char text[12];
  steps_text(text, sizeof(text));
  return STEPS_X + bezel_text_width(BG_NORMAL, text) + 7;
}

// Down the left of the time, under the step count: a narrow scale filling up towards the day's
// goal (ticks every tenth, longer at half and at the goal).
#define STEPS_GOAL_DEFAULT 10000
static void draw_steps_scale(void) {
  const GColor ink = s_col[COL_WEEKDAY];
  const int goal = s_settings.steps_goal ? s_settings.steps_goal : STEPS_GOAL_DEFAULT;
  char text[12];
  steps_text(text, sizeof(text));
  const int tw = bezel_text_width(BG_NORMAL, text);
  const int top0 = s_layout_variant == 3 ? BOX_TOP + WX_H + 6 : s_layout_variant == 2 ? BOX_TOP + WX_H + 6 + tw + 6 : s_layout_variant ? TIME_Y + 2 : BOX_TOP + WX_H + 6;
  const int top = top0, bottom = TIME_Y + TIME_H - 2, h = bottom - top;
  const int lit = s_steps <= 0 ? 0 : s_steps >= goal ? h : h * s_steps / goal;
  fill(3, top, 3, h - lit, s_ghost, true);
  fill(3, bottom - lit, 3, lit, ink, false);
  for (int k = 0; k <= 10; k++) fill(7, top + h * k / 10, k % 5 ? 2 : 4, 1, k % 5 ? s_ghost : ink, false);
  if (s_layout_variant == 2) {  // on its side, reading up, over the scale
    bezel_draw_text_up(BG_NORMAL, text, 1, top - 6, ink);
    return;
  }
  if (s_layout_variant == 3) {  // on its side, reading up, in the top row before the weekday
    bezel_draw_text_up(BG_NORMAL, text, 2, BOX_TOP + (WX_H + tw) / 2, ink);
    return;
  }
  const int cap = s_layout_variant ? TIME_Y - 3 - BEZEL_CAP[BG_NORMAL]
                                   : BOX_TOP + (BOX_BOTTOM - BOX_TOP - BEZEL_CAP[BG_NORMAL]) / 2;
  bezel_draw_text_on(BG_NORMAL, text, STEPS_X, cap, ink, s_lcd, DENSITY_FULL);
}

static void draw_time(void) {
  bool is24 = is_24h();
  int hour = s_now.tm_hour;
  if (!is24) {
    hour %= 12;
    if (hour == 0) hour = 12;
  }
  const int ty = TIME_Y, tw = TIME_W, th = TIME_H;
  // Digit boxes (left edges) and the colon, spread like the original's.
  static const int X[4] = { STEPS_W + 2, STEPS_W + 42, STEPS_W + 98, STEPS_W + 140 };
  const int colon_x = STEPS_W + 85;
  enum { FONT_TIME_DX = 0 };
  // (PM is an indicator: see draw_indicators.)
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
    if (s_quiet) draw_font_colon_line((c1 + c2) / 2, base);
    else font_draw_centered(FG_TIME, ':', (c1 + c2) / 2, base, s_col[COL_COLON]);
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
    if (s_fill == FILL_DOTS) {
      for (int i = 0; i < 9; i++) fill(colon_x + i % 3 * 3 - 1, cy + i / 3 * 3 - 1, 2, 2, s_col[COL_COLON], false);
    } else {
      fill(colon_x, cy, dot, dot, s_col[COL_COLON], false);
      if (s_fill == FILL_HOLLOW) fill(colon_x + 2, cy + 2, dot - 4, dot - 4, s_lcd, false);
    }
  }
  draw_digit(X[2], ty, tw, th, s_now.tm_min / 10, s_col[COL_MINUTES]);
  draw_digit(X[3], ty, tw, th, s_now.tm_min % 10, s_col[COL_MINUTES]);
}

// The bottom line of something `h` px tall in the bottom row, centred between the divider line
// and the bottom of the LCD.
static int row3_base(int h) {
  const int top = ROW3_LINE_Y + 2, bottom = LCD_Y + LCD_H - 1;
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
#define RANGE_DIGIT_H 30
#define RANGE_DIGIT_W_MAX 17  // (39 px tall: as tall as the row has room for)
#define RANGE_LOW_X 6     // the low's slot (each RANGE_SLOT_W wide, clear of corner brackets)
#define RANGE_HIGH_X 57   // the high's
#define RANGE_FEELS_X 108 // and the feels-like temperature's
#define RANGE_DIV_X 54    // the dividers between them
#define RANGE_DIV2_X 105
#define RANGE_SLOT_W 45   // each one's width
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
static int one_width(int w) { return s_matrix ? 3 * (w / 5) - 1 : 5; }

static int number_width(const char *text, int w) {
  int total = -2;
  for (int k = 0; text[k]; k++) total += (text[k] == '1' ? one_width(w) : w) + 2;
  return total;
}

static void draw_number(int x, int y, int w, int h, const char *text, GColor ink) {
  const bool ghosts = s_settings.ghosts;
  s_settings.ghosts = false;
  for (int k = 0; text[k]; k++) {
    if (text[k] == '1' && s_matrix) draw_matrix_sign(x, y, h, true, w / 5, ink);
    else if (text[k] == '1') draw_segments(x + one_width(w) - w, y, w, h, SEG_B | SEG_C, SEG_B | SEG_C, ink);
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
static int range_digit_h(int w) { return w * RANGE_DIGIT_H / RANGE_DIGIT_W; }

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

static void draw_temperature_range(void) {
  const bool valid = range_valid(), feels_valid = weather_valid() && s_weather.has_feels;
  const int lo = s_weather.temp_min, hi = s_weather.temp_max, feels = s_weather.feels;
  const int w = font_active() ? RANGE_DIGIT_W : range_digit_w(lo, hi, feels, valid, feels_valid);
  const FontGroup g = font_active() ? range_group(lo, hi, feels, valid, feels_valid) : FG_RANGE;
  draw_range_value(RANGE_LOW_X, lo, valid, RANGE_LOW, w, g, s_col[COL_DATE]);
  draw_range_value(RANGE_HIGH_X, hi, valid, RANGE_HIGH, w, g, s_col[COL_DATE]);
  draw_range_value(RANGE_FEELS_X, feels, feels_valid, RANGE_FEELS, w, g, s_col[COL_DATE]);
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
static void draw_rules(void) {
  const GColor c = s_col[COL_RULES];
  const int y0 = ROW3_LINE_Y, yb = LCD_Y + LCD_H - 1, xd = ROW3_DIV_X;
  switch (s_settings.line_style) {
    case LINES_SEGMENTED:  // dashes, like an instrument display
      for (int x = 2; x < xd; x += 9) fill(x, y0, x + 6 > xd ? xd - x : 6, 2, c, false);
      for (int y = y0 + 4; y <= yb; y += 7) fill(xd, y, 2, y + 4 > yb + 1 ? yb + 1 - y : 4, c, false);
      break;
    case LINES_RULER:  // a hairline with ruler ticks, a longer one every 32 px
      fill(LCD_X, y0, xd - LCD_X, 1, c, false);
      for (int x = 4; x < xd; x += 8) fill(x, y0 + 1, 1, x % 32 == 4 ? 3 : 1, c, false);
      fill(xd, y0, 1, yb - y0 + 1, c, false);
      for (int y = y0 + 8; y < yb; y += 8) fill(xd + 1, y, 2, 1, c, false);
      break;
    case LINES_BRACKETS: {  // no lines: each box's four corners, except the two at the bottom
                            // outer ends while the LCD's own corner brackets are there (the
                            // matching window edge), 2 px below them
      const int outer_bottom = s_settings.edge_style == EDGE_MATCH ? 0 : CORNER_BL | CORNER_BR;
      draw_brackets(2, xd - 3, y0 + 1, yb - 1, (CORNER_TL | CORNER_TR | CORNER_BR) | (outer_bottom & CORNER_BL),
                    10, 2, c);
      break;
    }
    case LINES_HUD: {  // the line splits into two 45-degree arms that meet the divider, with angled tips
      const int arm = 12;
      fill(6, y0, xd - arm - 6 + 1, 2, c, false);
      for (int i = 0; i < arm; i++) fill(xd - arm + i, y0 + i, 2, 1, c, false);
      fill(xd, y0 + arm - 1, 2, yb - y0 - arm + 2, c, false);
      for (int i = 0; i <= 4; i++) fill(6 - i, y0 + i, 2, 1, c, false);
      break;
    }
    default:
      fill(LCD_X, y0, xd + 2 - LCD_X, 2, c, false);
      fill(xd, y0, 2, yb - y0 + 1, c, false);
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
static int top_temp_start(void) {
  const bool valid = weather_valid();
  const int temp = display_temp(s_weather.temp);
  char text[6];
  if (font_active()) {
    if (valid) snprintf(text, sizeof(text), "%d", temp);
    else snprintf(text, sizeof(text), "--");
    return 182 - font_text_width(FG_RANGE, text);
  }
  if (valid) snprintf(text, sizeof(text), "%d", abs(temp));
  else snprintf(text, sizeof(text), "--");
  return 182 - number_width(text, 16) - (valid && temp < 0 ? 9 : 0);
}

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
    font_draw_text(FG_RANGE, text, start, 0, y + (h + font_height(FG_RANGE)) / 2, ALIGN_LEFT, ink, DENSITY_FULL);
    draw_dots(184, y + (h - font_height(FG_RANGE)) / 2, DEGREE_BITS, 7, 7, 1, 1, true, ink);
    return;
  }
  // In segments or dots: a minus only below zero, then lit digits 16 px wide (a narrow 1).
  if (neg && s_matrix) draw_matrix_sign(start, y, h, false, 3, ink);
  else if (neg) draw_segments(start, y, 7, h, SEG_G, SEG_G, ink);
  draw_number(start + (neg ? 9 : 0), y, 16, h, text, ink);
  draw_dots(184, y, DEGREE_BITS, 7, 7, 1, 1, true, ink);
}

// The dotted LCD background: the unlit segments' colour on a quarter of the background's pixels
// (the same ordered dither as the unlit segments), wherever the background shows, in the LCD and
// the Center tab edge's raised middle.
#define LCD_DOTS_DENSITY 4
static void draw_lcd_dots(void) {
  const bool tab = s_settings.edge_style == EDGE_TAB;
  for (int y = LCD_Y - 3; y < LCD_Y + LCD_H + 3; y++) {
    const bool in_lcd = y >= LCD_Y && y < LCD_Y + LCD_H;
    if (!in_lcd && !tab) continue;
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, y);
    const int x0 = in_lcd ? LCD_X : 68, x1 = in_lcd ? LCD_X + LCD_W : LCD_W - 68;
    for (int x = x0; x < x1; x++) {
      if (row.data[x] == s_lcd.argb && BAYER4[y & 3][x & 3] < LCD_DOTS_DENSITY) row.data[x] = s_ghost.argb;
    }
  }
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
  use_digits(AREA_TIME);
  draw_time();
  draw_steps_scale();
  use_digits(AREA_OTHER);
  draw_rules();
  draw_temperature_range();
  draw_weather_box();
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
static void draw_battery_icon(GContext *ctx, int x, int y, GColor ink) {
  static const char *const BOLT[] = { "..##", ".##.", "####", ".##.", "##.." };
  const int pct = s_battery.charge_percent, fill = (14 * pct + 50) / 100;
  graphics_context_set_stroke_color(ctx, ink);
  graphics_draw_rect(ctx, GRect(x, y, 18, 10));
  graphics_context_set_fill_color(ctx, ink);
  graphics_fill_rect(ctx, GRect(x + 18, y + 3, 2, 4), 0, GCornerNone);
  if (fill > 0) graphics_fill_rect(ctx, GRect(x + 2, y + 2, fill, 6), 0, GCornerNone);
  if (s_battery.is_charging) draw_icon(ctx, x + 7, y + 2, BOLT, 5, fill > 6 ? s_col[COL_CASE] : ink);
}

// Top bezel: a battery icon and the level, and footprints and the step
// count; or the custom texts when those are switched off. The right text takes the width it
// needs (up to TOP_RIGHT_MAX) and the left text gets the rest.
static void draw_top_bezel(GContext *ctx) {
  static const char *const FEET[] = {  // two footprints (sole and heel), the right one ahead
    "........###.", ".......#####", ".......#####", ".......#####", ".###...#####", "#####...###.",
    "#####.......", "#####...###.", "#####...###.", ".###........", "............", ".###........",
    ".###........",
  };
  enum { ICON_GAP = 4, BATTERY_W = 20, FEET_W = 12 };
  char left[24], right[24];
  if (s_settings.show_battery) {
    snprintf(left, sizeof(left), "%d", s_battery.charge_percent);  // (the icon says it's a percentage)
  } else {
    snprintf(left, sizeof(left), "%s", s_settings.top_left);
  }
  if (!s_settings.show_steps) {
    snprintf(right, sizeof(right), "%s", s_settings.top_right);
  } else if (s_steps >= 10000) {  // in thousands, rounded down: 12K
    snprintf(right, sizeof(right), "%dK", s_steps / 1000);
  } else if (s_steps >= 1000) {  // with one decimal: 5.2K
    snprintf(right, sizeof(right), "%d.%dK", s_steps / 1000, s_steps % 1000 / 100);
  } else if (s_steps >= 0) {
    snprintf(right, sizeof(right), "%d", s_steps);
  } else {
    snprintf(right, sizeof(right), "--");
  }
  // The battery level and the step count are 11 px tall, short enough to stay clear of the
  // Center tab window edge's raised middle. The custom texts are 13 px, or both 11 px when the
  // left one doesn't fit beside the right one.
  const int left_x = 10 + (s_settings.show_battery ? BATTERY_W + ICON_GAP : 0);
  BezelGroup g = BG_NORMAL, gl, gr;
  int right_w, right_start;
  for (;;) {
    gl = s_settings.show_battery ? BG_SMALL : g;
    gr = s_settings.show_steps ? BG_SMALL : g;
    right_w = bezel_width(gr, right, TOP_RIGHT_MAX - 4) + 4;
    if (right_w > TOP_RIGHT_MAX) right_w = TOP_RIGHT_MAX;
    right_start = 190 - right_w - (s_settings.show_steps ? FEET_W + ICON_GAP : 0);
    if (g == BG_SMALL || bezel_fits(gl, left, right_start - left_x - 4)) break;
    g = BG_SMALL;
  }
  draw_bezel_text(ctx, BAR_TOP, gr, right, 190 - right_w, right_w, GTextAlignmentRight, s_col[COL_TOP_RIGHT]);
  if (s_settings.show_steps) {  // the footprints just left of the number
    draw_icon(ctx, right_start + 2, TOP_CAP_Y, FEET, ARRAY_LENGTH(FEET), s_col[COL_TOP_RIGHT]);
  }
  if (s_settings.show_battery) draw_battery_icon(ctx, 10, TOP_CAP_Y + 1, s_col[COL_TOP_LEFT]);
  draw_bezel_text(ctx, BAR_TOP, gl, left, left_x, right_start - left_x - 4, GTextAlignmentLeft, s_col[COL_TOP_LEFT]);
}

// Bottom bezel: a heart and the latest heart rate, the next sunrise or sunset, and the custom label.
// The chance of rain in the next hour on the bottom bezel, in the label's place, while it is above
// 0% (and the weather recent): a pill in the label's colour with a raindrop and the percentage,
// in the bezel font's smaller size. Returns whether it was drawn.
static bool in_round_rect(int px, int py, int x, int y, int w, int h, int r);
static bool draw_rain_pill(GContext *ctx) {
  static const char *const DROP[] = { "...#...", "..###..", ".#####.", ".#####.", "#######", "#######", "#######",
                                      ".#####.", "..###.." };
  if (!s_settings.show_rain || s_weather.rain <= 1 || !weather_valid()) return false;
  char text[6];
  snprintf(text, sizeof(text), "%d%%", s_weather.rain - 1);
  enum { DROP_W = 7, PAD = 5, GAP = 3, H = 17, R = 5 };
  const int tw = bezel_text_width(BG_SMALL, text), w = PAD + DROP_W + GAP + tw + PAD;
  // In the middle of the bezel (below the Center tab edge's raised middle).
  const int top = PBL_DISPLAY_HEIGHT - BEZEL_H + (s_settings.edge_style == EDGE_TAB ? 3 : 0);
  const int x = (PBL_DISPLAY_WIDTH - w) / 2, y = top + (PBL_DISPLAY_HEIGHT - top - H) / 2;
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
  return true;
}

static void draw_bottom_bezel(GContext *ctx) {
  static const char *const HEART[] = {
    "..###...###..", ".#####.#####.", "#############", "#############", "#############",
    ".###########.", "..#########..", "...#######...", "....#####....", ".....###.....", "......#......",
  };
  draw_icon(ctx, 12, BOTTOM_CAP_Y + 1, HEART, ARRAY_LENGTH(HEART), s_col[COL_BADGE]);
  char hr_text[12];
  if (s_hr > 0) snprintf(hr_text, sizeof(hr_text), "%d", s_hr);
  else snprintf(hr_text, sizeof(hr_text), "--");
  draw_bezel_text(ctx, BAR_BOTTOM, BG_NORMAL, hr_text, 30, 40, GTextAlignmentLeft, s_col[COL_HEART]);
  // While rain is possible in the next hour, the chance of rain in the middle.
  draw_rain_pill(ctx);
  // Bluetooth on the right, as far in as the heart on the left: lit while the phone is connected,
  // faint when not.
  static const char *const BT[] = { "...##....", "...###...", "...####..", "##.##.##.", ".######..", "..####...",
                                    "...##....", "..####...", ".######..", "##.##.##.", "...####..", "...###...",
                                    "...##...." };
  const GColor bt = s_connected ? s_col[COL_HEART] : mix_color(s_col[COL_HEART], s_col[COL_CASE], 1);
  draw_icon(ctx, PBL_DISPLAY_WIDTH - 12 - 9, PBL_DISPLAY_HEIGHT - BEZEL_H + (BEZEL_H - (int)ARRAY_LENGTH(BT)) / 2,
            BT, ARRAY_LENGTH(BT), bt);
}

#define INDICATORS 2  // BT and (in 12-hour time) PM

// One indicator: its label (NULL: not shown in this layout), whether it is on, and its colour when on.
typedef struct {
  const char *label;
  bool on;
  GColor ink;
} Indicator;

// The indicators' box: the bottom row's right box (its top-left corner, width and height).
#define IND_X0 (ROW3_DIV_X + 2)
#define IND_Y0 (ROW3_LINE_Y + 2)
#define IND_W (LCD_W - ROW3_DIV_X - 2)
#define IND_H (LCD_Y + LCD_H - ROW3_LINE_Y - 2)

// The "Dot matrix" style's indicator labels: 3x5 letters of 2x2 px dots (10 px tall), 2 px apart.
static const char *tiny_letter(char ch) {
  switch (ch) {
    case 'B': return "##.#.###.#.###.";
    case 'C': return "####..#..#..###";
    case 'D': return "##.#.##.##.###.";
    case 'E': return "####..####..###";
    case 'F': return "####..####..#..";
    case 'G': return "####..#.##.####";
    case 'H': return "#.##.#####.##.#";
    case 'L': return "#..#..#..#..###";
    case 'M': return "#.########.##.#";
    case 'P': return "####.#####..#..";
    case 'S': return "####..###..####";
    case 'T': return "###.#..#..#..#.";
    case 'U': return "#.##.##.##.####";
    default:  return NULL;
  }
}

static void draw_tiny_label(const char *text, GRect cell, int align, GColor color, int density) {
  const int tw = 8 * (int)strlen(text) - 2;
  int x = align == ALIGN_RIGHT ? cell.origin.x + cell.size.w - tw
      : align == ALIGN_LEFT ? cell.origin.x : cell.origin.x + (cell.size.w - tw) / 2;
  const int y = cell.origin.y + (cell.size.h - 10) / 2;
  for (; *text; text++, x += 8) {
    const char *bits = tiny_letter(*text);
    for (int i = 0; bits && i < 15; i++) {
      if (bits[i] != '#') continue;
      for (int k = 0; k < 4; k++) {  // the dot's 4 pixels, dithered when off
        const int px = x + i % 3 * 2 + k % 2, py = y + i / 3 * 2 + k / 2;
        if (density >= DENSITY_FULL || BAYER4[py & 3][px & 3] < density) fill(px, py, 1, 1, color, false);
      }
    }
  }
}

// Whether an indicator label is drawn in the bezel font's label size: in the styles without a
// font of their own (not the dot matrix), if it has the characters and fits `w`.
static bool bezel_label(const char *label, int w) {
  return !font_active() && digit_style() != DIGITS_MATRIX && digit_style() != DIGITS_MATRIX_DOTTED &&
         bezel_font_has(BG_LABEL, label) && bezel_text_width(BG_LABEL, label) <= w;
}

// An indicator label in `cell` (`align`: ALIGN_LEFT, ...) in `color` on `bg` (what the letters'
// edges blend into), dotted below DENSITY_FULL: the dot matrix's tiny letters, the digit style's
// font, or the bezel font's crisp 10 px capitals (the system font fitted to the cell if not).
static void draw_label(GContext *ctx, const char *label, GRect cell, int align, GColor color, GColor bg,
                       int density) {
  const bool matrix = digit_style() == DIGITS_MATRIX || digit_style() == DIGITS_MATRIX_DOTTED;
  if (!matrix && !font_active() && !bezel_label(label, cell.size.w)) {
    draw_fitted_text(ctx, label, cell, LABEL_H, color, density, align);
    return;
  }
  if (!(s_fb = graphics_capture_frame_buffer(ctx))) return;
  if (matrix) {
    draw_tiny_label(label, cell, align, color, density);
  } else if (font_active()) {
    s_text_bg = bg;
    font_draw_text(FG_LABEL, label, cell.origin.x, cell.size.w,
                   cell.origin.y + (cell.size.h + font_height(FG_LABEL)) / 2, align, color, density);
    s_text_bg = (GColor){ .argb = 0 };
  } else {
    const int tw = bezel_text_width(BG_LABEL, label);
    const int x = cell.origin.x + (align == ALIGN_RIGHT ? cell.size.w - tw : align == ALIGN_LEFT ? 0 : (cell.size.w - tw) / 2);
    bezel_draw_text_on(BG_LABEL, label, x, cell.origin.y + (cell.size.h - BEZEL_CAP[BG_LABEL]) / 2, color, bg, density);
  }
  graphics_release_frame_buffer(ctx, s_fb);
  s_fb = NULL;
}

// An indicator's label in `cell`: lit, or faint dots when off.
static void draw_indicator_label(GContext *ctx, const Indicator *ind, GRect cell, int align) {
  draw_label(ctx, ind->label, cell, align, ind->on ? ind->ink : s_ghost, s_lcd,
             ind->on ? DENSITY_FULL : s_label_off_density);
}

// The width of an indicator label as draw_indicator_label draws it.
static int indicator_label_width(const char *label) {
  if (digit_style() == DIGITS_MATRIX || digit_style() == DIGITS_MATRIX_DOTTED) {
    return 8 * (int)strlen(label) - 2;
  }
  if (font_active()) return font_text_width(FG_LABEL, label);
  if (bezel_label(label, FIT_MAX_W)) return bezel_text_width(BG_LABEL, label);
  return graphics_text_layout_get_content_size(label, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                                               GRect(0, 0, FIT_MAX_W, 30), GTextOverflowModeTrailingEllipsis,
                                               GTextAlignmentLeft).w;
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

// Pills: each indicator in its own rounded outline; an active one is filled with its colour and
// its label cut out of it, an inactive one is a faint dotted outline with a faint label.
// The pills, one above the other in the middle of the box.
#define PILL_W 28
#define PILL_H 17
#define PILL_R 4
#define PILL_GAP_Y 4
static void draw_indicator_pills(GContext *ctx, const Indicator *ind) {
  const int pw = PILL_W, ph = PILL_H, pr = PILL_R;
  int n = 0;  // BT and (in 12-hour time) PM, from the top
  for (int i = 0; i < INDICATORS; i++) n += ind[i].label != NULL;
  const int x = IND_X0 + (IND_W - pw) / 2, y0 = IND_Y0 + (IND_H - n * ph - (n - 1) * PILL_GAP_Y) / 2;
  for (int i = 0; i < INDICATORS; i++) {
    if (!ind[i].label || (!ind[i].on && !s_settings.ghosts)) continue;
    const int y = y0 + i * (ph + PILL_GAP_Y);
    // A lit pill's label: black, except in a pill darker than dark gray (black, navy, dark red...):
    // there the LCD's colour, or white on a dark LCD.
    const GColor text = pill_is_dark(ind[i].ink) ? (pill_is_dark(s_lcd) ? GColorWhite : s_lcd) : GColorBlack;
    if (!(s_fb = graphics_capture_frame_buffer(ctx))) return;
    for (int yy = y; yy < y + ph; yy++) {
      GBitmapDataRowInfo row = gbitmap_get_data_row_info(s_fb, yy);
      for (int xx = x; xx < x + pw; xx++) {
        if (!in_round_rect(xx, yy, x, y, pw, ph, pr)) continue;
        if (ind[i].on) {  // filled; the label goes on top
          row.data[xx] = ind[i].ink.argb;
        } else if (!in_round_rect(xx, yy, x + 1, y + 1, pw - 2, ph - 2, pr - 1) &&
                   BAYER4[yy & 3][xx & 3] < s_label_off_density) {  // the outline, in dots
          row.data[xx] = s_ghost.argb;
        }
      }
    }
    graphics_release_frame_buffer(ctx, s_fb);
    s_fb = NULL;
    const GRect cell = GRect(x + 1, y + (ph - LABEL_H) / 2, pw - 2, LABEL_H);
    if (ind[i].on) draw_label(ctx, ind[i].label, cell, ALIGN_CENTER, text, ind[i].ink, DENSITY_FULL);
    else draw_indicator_label(ctx, &ind[i], cell, ALIGN_CENTER);
  }
}

// Active only: the labels of the indicators that are on, right-justified one above the other,
// the block centred in the box. Nothing is shown for the others.
static void draw_indicator_active(GContext *ctx, const Indicator *ind) {
  int count = 0, w = 0;  // w: the widest lit label
  for (int i = 0; i < INDICATORS; i++) {
    if (!ind[i].label || !ind[i].on) continue;
    count++;
    const int lw = indicator_label_width(ind[i].label);
    if (lw > w) w = lw;
  }
  if (w > IND_W - 4) w = IND_W - 4;
  const int x0 = IND_X0 + (IND_W - w) / 2;
  int n = 0;
  for (int i = 0; i < INDICATORS; i++) {
    if (!ind[i].label || !ind[i].on) continue;
    const int y = IND_Y0 + (IND_H - (20 * count - 8)) / 2 + 20 * n;
    draw_indicator_label(ctx, &ind[i], GRect(x0, y, w, 12), ALIGN_RIGHT);
    n++;
  }
}

// Icons (double-size pixel art), in one row: Bluetooth, charging and daylight saving time (the
// sun), with PM as a label below them in 12-hour time. Faint dots when off.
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

// Icons: Bluetooth, with PM (12-hour time) under it.
static void draw_indicator_icons(GContext *ctx, const Indicator *ind) {
  static const char *const BT[] = { "..#..", "..##.", "#.#.#", ".###.", "..#..", ".###.", "#.#.#", "..##.", "..#.." };
  const bool pm = ind[1].label != NULL;
  const int top = IND_Y0 + (pm ? (IND_H - 18 - 6 - LABEL_H) / 2 : (IND_H - 18) / 2);  // the icon's 18 rows
  if (ind[0].on || s_settings.ghosts) {
    if (!(s_fb = graphics_capture_frame_buffer(ctx))) return;
    draw_icon_2x(IND_X0 + (IND_W - 10) / 2, top, BT, ARRAY_LENGTH(BT), ind[0].on ? ind[0].ink : s_ghost,
                 ind[0].on ? DENSITY_FULL : s_label_off_density);
    graphics_release_frame_buffer(ctx, s_fb);
    s_fb = NULL;
  }
  if (pm && (ind[1].on || s_settings.ghosts)) {
    draw_indicator_label(ctx, &ind[1], GRect(IND_X0 + (IND_W - 24) / 2, top + 18 + 6, 24, LABEL_H), ALIGN_CENTER);
  }
}

// The indicators, in the chosen style: lit (ink) when active, faint otherwise.
static void draw_indicators(GContext *ctx) {
  // P for PM (12-hour time only): small, in the empty left part of the time's first digit box, as on
  // the original.
  if (!is_24h()) {
    const Indicator pm = { "P", s_now.tm_hour >= 12, s_col[COL_PM] };
    // (under a font's digits; at the bottom with segments, beside a 12-hour 1's right-hand segments)
    // (the dot-matrix 1 has a foot: at the top there)
    const bool matrix = digit_style() == DIGITS_MATRIX || digit_style() == DIGITS_MATRIX_DOTTED;
    const int y = font_active() ? TIME_Y + (TIME_H + font_height(FG_TIME)) / 2 + 2
                : matrix ? TIME_Y + 1 : TIME_Y + TIME_H - LABEL_H;
    if (pm.on || s_settings.ghosts) draw_indicator_label(ctx, &pm, GRect(STEPS_W + 2, y, 24, LABEL_H), ALIGN_LEFT);
  }
  // Right of the low / high / feels-like, under the time: the watch's battery level in big digits
  // like theirs, with a small battery filled to the level over them.
  const GColor ink = s_col[COL_DATE];
  const int pct = s_battery.charge_percent, cx = (ROW3_DIV_X + 2 + LCD_W) / 2;
  char text[6];
  snprintf(text, sizeof(text), "%d", pct);
  const bool font = font_active();
  const int w = RANGE_DIGIT_W, h = font ? font_height(FG_RANGE) : RANGE_DIGIT_H;
  const int tw = font ? font_text_width(FG_RANGE, text) : number_width(text, w);
  const int y = row3_base(h) - h;  // the digits' top, level with the low / high / feels-like
  enum { BW = 15, BH = 8 };
  const int pw = bezel_text_width(BG_SMALL, "%");
  const int bx = cx - (BW + 3 + pw) / 2, by = y - BH - 4;  // the battery, then a % after it
  if (!(s_fb = graphics_capture_frame_buffer(ctx))) return;
  if (font) font_draw_text(FG_RANGE, text, cx - tw / 2, 0, y + h, ALIGN_LEFT, ink, DENSITY_FULL);
  else draw_number(cx - tw / 2, y, w, h, text, ink);
  fill(bx, by, BW - 2, 1, ink, false);
  fill(bx, by + BH - 1, BW - 2, 1, ink, false);
  fill(bx, by, 1, BH, ink, false);
  fill(bx + BW - 3, by, 1, BH, ink, false);
  fill(bx + BW - 2, by + 2, 2, BH - 4, ink, false);  // the nub
  fill(bx + 2, by + 2, (BW - 7) * pct / 100 + (pct > 0), BH - 4, ink, false);
  bezel_draw_text_on(BG_SMALL, "%", bx + BW + 3, by + (BH - BEZEL_CAP[BG_SMALL]) / 2, ink, s_lcd, DENSITY_FULL);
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
  graphics_release_frame_buffer(ctx, s_fb);
  s_fb = NULL;

  // Text goes through the regular text API, so it comes after the framebuffer
  // is released.
  draw_bottom_bezel(ctx);
  draw_indicators(ctx);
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
  if (s_settings.show_steps) update_steps();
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

// Copies a settings-page text into a fixed buffer, upper-cased to match the
// other printed text.
static void copy_upper(char *dst, size_t size, const char *src) {
  strncpy(dst, src, size - 1);
  dst[size - 1] = '\0';
  // The cut is in bytes but the settings page counts characters: if it landed inside a
  // multi-byte UTF-8 character, drop that whole character so the string stays valid.
  size_t len = strlen(dst);
  if (strlen(src) > len) {
    while (len > 0 && ((unsigned char)dst[len - 1] & 0xC0) == 0x80) len--;  // continuation bytes
    if (len > 0 && ((unsigned char)dst[len - 1] & 0xC0) == 0xC0) len--;  // their lead byte
    dst[len] = '\0';
  }
  for (char *c = dst; *c; c++) {
    if (*c >= 'a' && *c <= 'z') *c -= 'a' - 'A';
  }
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
  if ((t = dict_find(iter, MESSAGE_KEY_IndicatorStyle))) {
    const char *v = t->value->cstring;
    s_settings.indicator_style = strcmp(v, "active") == 0 ? IND_ACTIVE : strcmp(v, "icons") == 0 ? IND_ICONS
        : IND_PILLS;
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
  if ((t = dict_find(iter, MESSAGE_KEY_ShowBattery))) {
    s_settings.show_battery = tuple_int(t);
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_TopLeftText))) {
    copy_upper(s_settings.top_left, sizeof(s_settings.top_left), t->value->cstring);
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_ShowSteps))) {
    s_settings.show_steps = tuple_int(t);
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_TopRightText))) {
    copy_upper(s_settings.top_right, sizeof(s_settings.top_right), t->value->cstring);
    settings_changed = true;
  }
  // Bottom bezel
  if ((t = dict_find(iter, MESSAGE_KEY_BezelLabel))) {
    copy_upper(s_settings.bezel_label, sizeof(s_settings.bezel_label), t->value->cstring);
    settings_changed = true;
  }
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
        : strcmp(l, "brackets") == 0 ? LINES_BRACKETS : strcmp(l, "hud") == 0 ? LINES_HUD : LINES_SOLID;
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_CaseColor))) {
    // "black", "silver", or "custom" (colour in CaseCustom)
    const char *c = t->value->cstring;
    s_settings.silver = strcmp(c, "silver") == 0;
    s_settings.case_custom = strcmp(c, "custom") == 0;
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_CaseCustom))) {
    s_settings.case_argb = GColorFromHEX(tuple_int(t) & 0xFFFFFF).argb;  // 0xRRGGBB from the picker
    settings_changed = true;
  }
  if ((t = dict_find(iter, MESSAGE_KEY_Inverted))) {
    s_settings.inverted = tuple_int(t);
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
    if (s_settings.show_steps) update_steps();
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
    .show_battery = true,
    .top_left = "30 DAY BATT",
    .show_steps = true,
    .top_right = "WR 3ATM",
    .bezel_label = "PEBBLE",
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
  if (s_settings.line_style >= LINES_COUNT) s_settings.line_style = LINES_SOLID;
  if (s_settings.edge_style >= EDGE_COUNT) s_settings.edge_style = EDGE_MATCH;
  if (s_settings.indicator_style >= IND_COUNT) s_settings.indicator_style = IND_PILLS;
  if (s_settings.range_marks >= MARKS_COUNT) s_settings.range_marks = MARKS_TALL;
  if (s_settings.case_custom > 1) s_settings.case_custom = 0;
  if (s_settings.lcd_dots > 1) s_settings.lcd_dots = 0;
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
