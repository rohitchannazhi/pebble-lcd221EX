// Vibration patterns; the values are the watch's VibeChoice enum (see main.c).
var VIBE_PATTERNS = [
  { "label": "None", "value": "0" },
  { "label": "Short pulse", "value": "1" },
  { "label": "Long pulse", "value": "2" },
  { "label": "Double pulse", "value": "3" },
  { "label": "Triple pulse", "value": "4" },
  { "label": "Heartbeat", "value": "5" },
  { "label": "SOS", "value": "6" }
];

// The "Colors" section: every colour of the face, by place, from the top of the screen down. The
// ones in the group "colors" show only with the Custom theme (custom-clay.js); the bottom bar's
// background and the backlight always apply. The messageKeys are read in main.c (color_key), whose
// COLOR_DEFAULTS are the same as these.
function colorHeading(title, always) {
  var h = { "type": "heading", "defaultValue": title, "size": 4 };
  if (!always) h.group = "colors";
  return h;
}
function colorItem(key, label, defaultValue) {
  return { "type": "color", "messageKey": key, "label": label, "defaultValue": defaultValue, "group": "colors" };
}

module.exports = [
  { "type": "heading", "defaultValue": "LCD 221" },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Clock & screen" },
      {
        "type": "select", "messageKey": "TimeFormat", "label": "Time format", "defaultValue": "auto",
        "description": "Follow watch uses the 12/24-hour setting of your watch.",
        "options": [
          { "label": "Follow watch", "value": "auto" },
          { "label": "24-hour", "value": "24" },
          { "label": "12-hour", "value": "12" }
        ]
      },
      {
        "type": "toggle", "messageKey": "TimeZero", "label": "Leading zero in 24-hour time", "defaultValue": true,
        "description": "07:05 instead of 7:05."
      },
      {
        "type": "toggle", "messageKey": "TimeZero12", "label": "Leading zero in 12-hour time", "defaultValue": false,
        "description": "07:05 instead of 7:05."
      },
      {
        "type": "select", "messageKey": "DigitStyle", "label": "Digit style", "defaultValue": "segment",
        "description": "Every number on the LCD (not the rain and steps row), with faint unlit segments or dots. Hollow segments and Modern Bold show the weekday in 14-segment letters; the dotted styles and Blocky in dots. The two dotted styles differ in the smaller numbers: dotted segments, or 5x7 dot-matrix digits.",
        "options": [
          { "label": "7-segment", "value": "segment" },
          { "label": "Classic Bold", "value": "classicbold" },
          { "label": "Dotted segments", "value": "dotted" },
          { "label": "Dotted, matrix numbers", "value": "matrixdot" },
          { "label": "Hollow segments", "value": "hollow" },
          { "label": "Modern Bold", "value": "bold" },
          { "label": "Blocky dot matrix", "value": "blocky" },
          { "label": "Bebas Neue", "value": "bebas" },
          { "label": "Teko", "value": "teko" },
          { "label": "Technical", "value": "technical" }
        ]
      },
      {
        "type": "toggle", "messageKey": "Ghosts", "label": "Show unlit segments",
        "defaultValue": true,
        "description": "Faintly show the segments that are off, like a real LCD."
      },
      {
        "type": "select", "messageKey": "LcdBackground", "label": "Screen texture", "defaultValue": "plain",
        "description": "Dots are in the unlit segments' color.",
        "options": [
          { "label": "Plain", "value": "plain" },
          { "label": "25% dots", "value": "dots" }
        ]
      }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Weather" },
      {
        "type": "select", "messageKey": "TempUnit", "label": "Temperature unit",
        "defaultValue": "auto",
        "description": "Follow watch shows Fahrenheit when your watch uses imperial units, otherwise Celsius.",
        "options": [
          { "label": "Follow watch", "value": "auto" },
          { "label": "Celsius", "value": "C" },
          { "label": "Fahrenheit", "value": "F" }
        ]
      },
      {
        "type": "toggle", "messageKey": "ShowRain", "label": "Chance of rain",
        "defaultValue": true,
        "description": "In the row under the weekday, while rain is possible in the next hour."
      }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Bottom bar" },
      {
        "type": "select", "messageKey": "LineStyle", "label": "Border style", "defaultValue": "hud",
        "options": [
          { "label": "Solid line", "value": "hud" },
          { "label": "Segmented", "value": "segmented" },
          { "label": "Ruler ticks", "value": "ruler" },
          { "label": "Corner brackets", "value": "brackets" }
        ]
      },
      {
        "type": "select", "messageKey": "EdgeStyle", "label": "Border shape", "defaultValue": "match",
        "options": [
          { "label": "Straight", "value": "match" },
          { "label": "Stepped", "value": "tab" }
        ]
      },
      {
        "type": "select", "messageKey": "RangeMarks", "label": "Low / high / feels-like marks", "defaultValue": "tall",
        "options": [
          { "label": "Chevrons", "value": "tall" },
          { "label": "Triangles", "value": "triangles" },
          { "label": "LO / HI / FL", "value": "lohi" }
        ]
      },
      {
        "type": "select", "messageKey": "BottomBar", "label": "Bar texture", "defaultValue": "plain",
        "options": [
          { "label": "Plain", "value": "plain" },
          { "label": "25% dots", "value": "dots" }
        ]
      }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Colors" },
      {
        "type": "select", "messageKey": "ColorTheme", "label": "Color theme", "defaultValue": "light",
        "description": "Custom lets you choose the color of every part. The watch has 64 colors; a color that would not show on its background gives way to one that does.",
        "options": [
          { "label": "Light", "value": "light" },
          { "label": "Dark", "value": "dark" },
          { "label": "Custom", "value": "custom" }
        ]
      },
      colorHeading("Screen"),
      colorItem("ColLcd", "Background", "ffffff"),
      colorItem("ColUnlit", "Unlit segments", "aaaaaa"),
      colorHeading("Top row"),
      colorItem("ColWeekday", "Weekday, date and steps", "000000"),
      colorItem("ColRight", "Weather and temperature", "000000"),
      colorHeading("Status row"),
      colorItem("ColLabel", "Chance of rain", "ffffff"),
      colorItem("ColBt", "Bluetooth off", "000000"),
      colorItem("ColPm", "P (afternoon, 12-hour time)", "000000"),
      colorHeading("Clock"),
      colorItem("ColHours", "Hours", "000000"),
      colorItem("ColColon", "Colon", "000000"),
      colorItem("ColMinutes", "Minutes", "000000"),
      colorHeading("Bottom bar", true),
      {
        "type": "color", "messageKey": "BarColor", "label": "Background", "defaultValue": "000000"
      },
      colorItem("ColTopRight", "Low / high / feels-like", "ffffff"),
      colorItem("ColSig", "Divider lines", "555555"),
      colorItem("ColRules", "Border", "000000"),
      colorHeading("Battery"),
      colorItem("ColDate", "Text", "ffffff"),
      colorItem("ColChg", "Plate", "000000"),
      colorItem("ColFrame", "Charge", "55aaff"),
      colorHeading("Heart rate"),
      colorItem("ColHeart", "Number", "000000"),
      colorItem("ColBadge", "Heart", "000000"),
      colorHeading("Backlight", true),
      {
        "type": "select", "messageKey": "BacklightColor", "label": "Color",
        "defaultValue": "system",
        "options": [
          { "label": "System default", "value": "system" },
          { "label": "Amber", "value": "FFA020" },
          { "label": "Warm white", "value": "FFD8A0" },
          { "label": "Red", "value": "FF2000" },
          { "label": "Orange", "value": "FF6000" },
          { "label": "Yellow", "value": "FFE000" },
          { "label": "Green", "value": "30FF40" },
          { "label": "Cyan", "value": "00E0FF" },
          { "label": "Blue", "value": "2060FF" },
          { "label": "Purple", "value": "A040FF" },
          { "label": "Pink", "value": "FF40A0" },
          { "label": "Custom color...", "value": "custom" }
        ]
      },
      {
        "type": "color", "messageKey": "BacklightCustom", "label": "Custom color", "defaultValue": "ffaa00",
        "description": "The backlight LED may look a bit different from the swatch."
      }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Night mode" },
      {
        "type": "toggle", "messageKey": "NightMode", "label": "Night mode",
        "defaultValue": false,
        "description": "From sunset to sunrise: its own colors, black on white with red minutes and heart and a blue battery, instead of the ones above."
      },
      {
        "type": "select", "messageKey": "NightDigits", "label": "Night digit style", "defaultValue": "day",
        "description": "The digits from sunset to sunrise; the day's style comes back at sunrise. Same as day uses 7-segment instead of the dotted styles, too faint at night.",
        "options": [
          { "label": "Same as day", "value": "day" },
          { "label": "7-segment", "value": "segment" },
          { "label": "Classic Bold", "value": "classicbold" },
          { "label": "Hollow segments", "value": "hollow" },
          { "label": "Modern Bold", "value": "bold" },
          { "label": "Bebas Neue", "value": "bebas" },
          { "label": "Teko", "value": "teko" },
          { "label": "Technical", "value": "technical" }
        ]
      }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Vibration" },
      {
        "type": "select", "messageKey": "VibeDisconnect", "label": "When the phone disconnects",
        "defaultValue": "3",
        "options": VIBE_PATTERNS
      },
      {
        "type": "select", "messageKey": "VibeConnect", "label": "When the phone reconnects",
        "defaultValue": "1",
        "description": "No vibration during Quiet Time.",
        "options": VIBE_PATTERNS
      }
    ]
  },
  { "type": "submit", "defaultValue": "Save" },
  {
    "type": "section",
    "items": [
      {
        "type": "button", "id": "resetDefaults", "defaultValue": "Reset to defaults",
        "description": "Tap twice to put every setting back to its default, then tap Save to apply."
      }
    ]
  }
];
