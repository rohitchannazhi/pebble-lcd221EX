// Settings saved by an earlier version of the settings page, turned into today's (a flat
// { messageKey: value }, as Clay keeps them on the phone). Used by index.js before the page opens,
// and by tools/check/render.js, so older specs still work.
var STYLES = {  // digit styles that are gone, and what stands in for them (current_style in main.c)
  iceberg: 'bebas', quantico: 'bebas', orbitron: 'bebas', squada: 'bebas', light: 'bold', matrix: 'matrixdot'
};
var BARS = { black: 0x000000, darkgray: 0x555555, silver: 0xAAAAAA, white: 0xFFFFFF };
var GONE = ['CustomColors', 'Inverted', 'CaseColor', 'CaseCustom', 'ColEdge', 'ColCase', 'ColTopLeft', 'ColMute',
            'ColDst', 'StepsGoal', 'WeatherPanel', 'PanelGrain'];

function isDark(rgb) {  // is_dark in main.c, on the watch's four levels a channel
  function level(shift) { return Math.round(((rgb >> shift) & 255) / 85); }
  return 299 * level(16) + 587 * level(8) + 114 * level(0) < 1500;
}

module.exports = function (saved) {
  var out = {};
  Object.keys(saved).forEach(function (k) { out[k] = saved[k]; });
  // One Color theme instead of the Inverted and Use custom colors switches (custom won).
  if (out.ColorTheme === undefined && (out.CustomColors !== undefined || out.Inverted !== undefined)) {
    out.ColorTheme = +out.CustomColors ? 'custom' : +out.Inverted ? 'dark' : 'light';
  }
  // One colour picker for the bottom bar instead of a list of names and a picker.
  if (out.BarColor === undefined && out.CaseColor !== undefined) {
    var named = BARS[out.CaseColor];
    if (named !== undefined) out.BarColor = named;
    else if (out.CaseCustom !== undefined) out.BarColor = out.CaseCustom;
  }
  // Colours that could not show (the same as what is behind them) were drawn in another one: the
  // pickers now say which. (The same rules as in main.c.)
  if (saved.ColorTheme === undefined && out.ColLcd !== undefined) {
    var bar = out.BarColor || 0;
    ['ColBadge', 'ColHeart', 'ColBt', 'ColPm'].forEach(function (k) {
      if (out[k] === out.ColLcd && out.ColWeekday !== undefined) out[k] = out.ColWeekday;
    });
    if (out.ColTopRight === bar) out.ColTopRight = isDark(bar) ? 0xFFFFFF : 0x000000;
    ['ColChg', 'ColFrame'].forEach(function (k) {
      if ((out[k] === out.ColLcd || out[k] === bar) && out.ColRules !== undefined) out[k] = out.ColRules;
    });
  }
  if (out.EdgeStyle === 'notched') out.EdgeStyle = 'match';
  ['DigitStyle', 'NightDigits'].forEach(function (k) { if (STYLES[out[k]]) out[k] = STYLES[out[k]]; });
  GONE.forEach(function (k) { delete out[k]; });
  return out;
};
