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

// The "Custom colors" section: one colour picker per part of the face, all in the group
// "colors" so custom-clay.js can show them only while "Use custom colors" is on. The defaults
// are the normal theme (black on white); the messageKeys are read in main.c (COLOR_KEYS).
function colorHeading(title) {
  return { "type": "heading", "defaultValue": title, "size": 4, "group": "colors" };
}
function colorItem(key, label, defaultValue) {
  return { "type": "color", "messageKey": key, "label": label, "defaultValue": defaultValue, "group": "colors" };
}

module.exports = [
  { "type": "heading", "defaultValue": "LCD 221" },
  {
    "type": "section",
    "items": [
      {
        "type": "button", "id": "resetDefaults", "defaultValue": "Reset to defaults",
        "description": "Tap twice to put every setting back to its default, then tap Save at the bottom to apply."
      }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Time & date" },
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
        "type": "toggle", "messageKey": "TimeZero", "label": "Leading zero in the hour", "defaultValue": true,
        "description": "24-hour format only. Off shows 7:05 instead of 07:05, like the original watch."
      },
      {
        "type": "toggle", "messageKey": "TimeZero12", "label": "Leading zero in 12-hour time", "defaultValue": false,
        "description": "Shows 07:05 instead of 7:05."
      },
      {
        "type": "select", "messageKey": "RangeMarks", "label": "Min / max marks", "defaultValue": "tall",
        "description": "The bottom row shows today's low and high temperature and the feels-like temperature (a thermometer, or FL), for where your phone is.",
        "options": [
          { "label": "Chevrons", "value": "tall" },
          { "label": "Triangles", "value": "triangles" },
          { "label": "LO / HI / FL", "value": "lohi" }
        ]
      }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Temperature" },
      {
        "type": "select", "messageKey": "TempUnit", "label": "Temperature unit",
        "defaultValue": "auto",
        "description": "Follow watch shows Fahrenheit when your watch uses imperial units, otherwise Celsius.",
        "options": [
          { "label": "Follow watch", "value": "auto" },
          { "label": "Celsius", "value": "C" },
          { "label": "Fahrenheit", "value": "F" }
        ]
      }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Steps" },
      {
        "type": "select", "messageKey": "StepsGoal", "label": "Daily step goal", "defaultValue": "10000",
        "description": "The step count stands on its side in the top-left corner; the scale under it, down the left of the time, fills up towards this goal (a tick every tenth).",
        "options": [
          { "label": "5,000", "value": "5000" },
          { "label": "6,000", "value": "6000" },
          { "label": "7,500", "value": "7500" },
          { "label": "8,000", "value": "8000" },
          { "label": "10,000", "value": "10000" },
          { "label": "12,000", "value": "12000" },
          { "label": "12,500", "value": "12500" },
          { "label": "15,000", "value": "15000" },
          { "label": "20,000", "value": "20000" }
        ]
      }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Appearance" },
      {
        "type": "select", "messageKey": "CaseColor", "label": "Bottom bar color", "defaultValue": "black",
        "description": "The case: the bottom bar under the screen (with the weather panel part of the bottom bar, the panel too, unless Use custom colors is on: then the Weather panel background color) and the screen's cut corners.",
        "options": [
          { "label": "Black", "value": "black" },
          { "label": "Dark gray", "value": "darkgray" },
          { "label": "Silver", "value": "silver" },
          { "label": "White", "value": "white" },
          { "label": "Custom color...", "value": "custom" }
        ]
      },
      {
        "type": "color", "messageKey": "CaseCustom", "label": "Custom bottom bar color", "defaultValue": "0055aa",
        "description": "The bottom bar's text turns white or black to stay readable (unless Use custom colors is on)."
      },
      {
        "type": "select", "messageKey": "BottomBar", "label": "Bottom bar dots", "defaultValue": "plain",
        "description": "25% dots on the bottom bar (and the weather panel, when it's part of the bottom bar), in a lighter shade of its color (darker on a light one).",
        "options": [
          { "label": "None", "value": "plain" },
          { "label": "25% dots", "value": "dots" }
        ]
      },
      {
        "type": "toggle", "messageKey": "Inverted", "label": "Inverted colors",
        "defaultValue": false,
        "description": "Light digits on a dark LCD, like a negative-display watch. The case keeps its color."
      },
      {
        "type": "toggle", "messageKey": "NightMode", "label": "Night mode",
        "defaultValue": false,
        "description": "From sunset to sunrise (the times come with the weather): a light gray case, a white LCD, black text (no unlit segments), red minutes and heart and dark gray lines, in the Night digit style below. Custom colors and Inverted colors apply in the day."
      },
      {
        "type": "select", "messageKey": "NightDigits", "label": "Night digit style", "defaultValue": "day",
        "description": "The digits from sunset to sunrise; the day's style comes back at sunrise. Same as day uses 7-segment instead of the dotted styles, too faint at night.",
        "options": [
          { "label": "Same as day", "value": "day" },
          { "label": "7-segment", "value": "segment" },
          { "label": "Classic Bold", "value": "classicbold" },
          { "label": "Hollow segments", "value": "hollow" },
          { "label": "Modern Light", "value": "light" },
          { "label": "Modern Bold", "value": "bold" },
          { "label": "Angular (based on Iceberg)", "value": "iceberg" },
          { "label": "Bebas Neue", "value": "bebas" },
          { "label": "Teko", "value": "teko" },
          { "label": "Tactical (based on Quantico)", "value": "quantico" },
          { "label": "Orbital (based on Orbitron)", "value": "orbitron" },
          { "label": "Squared (based on Squada One)", "value": "squada" }
        ]
      },
      {
        "type": "select", "messageKey": "DigitStyle", "label": "Digit style", "defaultValue": "segment",
        "description": "Every number on the LCD (not the top and bottom bars), with faint unlit segments or dots. Hollow segments and the Modern styles show the weekday in 14-segment letters; the Dot matrix styles and Dotted segments in dots.",
        "options": [
          { "label": "7-segment", "value": "segment" },
          { "label": "Classic Bold", "value": "classicbold" },
          { "label": "Dotted segments", "value": "dotted" },
          { "label": "Hollow segments", "value": "hollow" },
          { "label": "Modern Light", "value": "light" },
          { "label": "Modern Bold", "value": "bold" },
          { "label": "Dot matrix", "value": "matrix" },
          { "label": "Dot matrix, dotted clock", "value": "matrixdot" },
          { "label": "Blocky dot matrix", "value": "blocky" },
          { "label": "Angular (based on Iceberg)", "value": "iceberg" },
          { "label": "Bebas Neue", "value": "bebas" },
          { "label": "Teko", "value": "teko" },
          { "label": "Tactical (based on Quantico)", "value": "quantico" },
          { "label": "Orbital (based on Orbitron)", "value": "orbitron" },
          { "label": "Squared (based on Squada One)", "value": "squada" }
        ]
      },
      {
        "type": "select", "messageKey": "LineStyle", "label": "Divider lines", "defaultValue": "hud",
        "options": [
          { "label": "HUD chamfer", "value": "hud" },
          { "label": "Segmented", "value": "segmented" },
          { "label": "Ruler ticks", "value": "ruler" },
          { "label": "Corner brackets", "value": "brackets" }
        ]
      },
      {
        "type": "select", "messageKey": "EdgeStyle", "label": "Window edge", "defaultValue": "match",
        "description": "The lines above and below the display. With Use custom colors on, they take the LCD window edge colour.",
        "options": [
          { "label": "Match the dividers", "value": "match" },
          { "label": "Center tab", "value": "tab" },
          { "label": "Notched", "value": "notched" }
        ]
      },
      {
        "type": "toggle", "messageKey": "ShowRain", "label": "Chance of rain",
        "defaultValue": true,
        "description": "While rain is possible in the next hour (above 0%), a pill with a raindrop and the chance (e.g. 40%) in the middle of the bottom bezel. From the weather, for your location."
      },
      {
        "type": "select", "messageKey": "WeatherPanel", "label": "Weather panel", "defaultValue": "plain",
        "description": "The background behind today's low, high and feels-like: the screen's own, shaded, or with 25% dots (in light gray, dark gray with Inverted colors, or the Weather panel background color with Use custom colors on); or part of the bottom bar: in the Bottom bar color, or the Weather panel background color with Use custom colors on (and the bottom bar's dots), with no separate bottom bar below it. At night (Night mode), part of the bottom bar is black with white numbers.",
        "options": [
          { "label": "Plain", "value": "plain" },
          { "label": "Shaded", "value": "shaded" },
          { "label": "25% dots", "value": "dots" },
          { "label": "Part of the bottom bar", "value": "bar" }
        ]
      },
      {
        "type": "select", "messageKey": "LcdBackground", "label": "Screen background", "defaultValue": "plain",
        "description": "Dots on a quarter of the background, in the unlit segments' color (light gray, or dark gray with Inverted colors).",
        "options": [
          { "label": "Plain", "value": "plain" },
          { "label": "25% dots", "value": "dots" }
        ]
      },
      {
        "type": "toggle", "messageKey": "Ghosts", "label": "Show unlit segments",
        "defaultValue": true,
        "description": "Faintly show the segments that are off, like a real LCD."
      },
      {
        "type": "select", "messageKey": "BacklightColor", "label": "Backlight color",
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
      { "type": "heading", "defaultValue": "Custom colors" },
      {
        "type": "toggle", "messageKey": "CustomColors", "label": "Use custom colors", "defaultValue": false,
        "description": "Choose the color of every part of the watch face except the case, which keeps its Case color. While on, Inverted colors is ignored. The watch has 64 colors, so a color is rounded to the nearest one. Unlit segments are drawn as faint dots, so they look paler than the color you pick."
      },
      colorHeading("Bottom bezel"),
      colorItem("ColBadge", "Bottom bezel, heart", "ffffff"),
      colorItem("ColHeart", "Bottom bezel, heart rate", "ffffff"),
      colorItem("ColLabel", "Bottom bezel, chance of rain", "ffffff"),
      colorItem("ColPm", "Bottom bezel, PM (12-hour time)", "ffffff"),
      colorItem("ColBt", "Bottom bezel, BT", "ffffff"),
      colorHeading("LCD panel"),
      colorItem("ColEdge", "LCD window edge", "000000"),
      colorItem("ColLcd", "LCD background", "ffffff"),
      colorItem("ColUnlit", "Unlit segments and labels", "aaaaaa"),
      colorHeading("Top row"),
      colorItem("ColWeekday", "Steps, weekday and day", "000000"),
      colorHeading("Time"),
      colorItem("ColHours", "Hour digits", "000000"),
      colorItem("ColColon", "Colon", "000000"),
      colorItem("ColMinutes", "Minute digits", "000000"),
      colorHeading("Bottom row"),
      colorItem("ColTopRight", "Weather panel: low / high / feels-like, arrows and FL", "000000"),
      colorItem("ColTopLeft", "Weather panel background (Shaded, 25% dots or part of the bottom bar)", "aaaaaa"),
      colorItem("ColDate", "Battery", "000000"),
      colorItem("ColRules", "Divider lines", "000000"),
      colorItem("ColRight", "Temperature", "000000")
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Alerts" },
      {
        "type": "select", "messageKey": "VibeDisconnect", "label": "Vibrate on phone disconnect",
        "defaultValue": "3",
        "options": VIBE_PATTERNS
      },
      {
        "type": "select", "messageKey": "VibeConnect", "label": "Vibrate on phone reconnect",
        "defaultValue": "1",
        "description": "No vibration during Quiet Time.",
        "options": VIBE_PATTERNS
      }
    ]
  },
  { "type": "submit", "defaultValue": "Save" }
];
