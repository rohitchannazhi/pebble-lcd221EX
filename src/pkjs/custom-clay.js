// Runs inside the Clay settings page (injected via .toString(), so it must be
// self-contained). It hides settings that don't apply to the current choices and
// wires up the "Reset to defaults" button.
module.exports = function () {
  var clayConfig = this;

  clayConfig.on(clayConfig.EVENTS.AFTER_BUILD, function () {
    function item(key) { return clayConfig.getItemByMessageKey(key); }

    // The hour's leading zero only matters in the 24-hour format ("Follow watch" may be either).
    // The 12-hour one only matters in 12-hour time.
    var timeFormat = item('TimeFormat'), hourZero = item('TimeZero'), hourZero12 = item('TimeZero12');
    function syncHourZero() {
      if (timeFormat.get() === '12') hourZero.hide(); else hourZero.show();
      if (timeFormat.get() === '24') hourZero12.hide(); else hourZero12.show();
    }
    timeFormat.on('change', syncHourZero);
    syncHourZero();

    // A colour picker only matters while "Custom color..." is the backlight (case) choice.
    [['BacklightColor', 'BacklightCustom'], ['CaseColor', 'CaseCustom']].forEach(function (pair) {
      var choice = item(pair[0]), custom = item(pair[1]);
      function sync() { if (choice.get() === 'custom') custom.show(); else custom.hide(); }
      choice.on('change', sync);
      sync();
    });

    // The night digit style only matters with Night mode on.
    var nightMode = item('NightMode'), nightDigits = item('NightDigits');
    function syncNight() { if (nightMode.get()) nightDigits.show(); else nightDigits.hide(); }
    nightMode.on('change', syncNight);
    syncNight();

    // The individual colours only matter while "Use custom colors" is on (they are all in the
    // group "colors"); the Inverted switch is replaced by them then. (Case color always applies.)
    // (The low / high / feels-like shade only when they're on the screen, shaded or with dots: in the
    // bottom bar they take the bar's color.)
    var customColors = item('CustomColors'), inverted = item('Inverted');
    var panel = item('WeatherPanel'), shade = item('ColTopLeft');
    function syncColors() {
      var on = !!customColors.get();
      clayConfig.getItemsByGroup('colors').forEach(function (it) { if (on) it.show(); else it.hide(); });
      var shaded = panel.get() === 'shaded' || panel.get() === 'dots';
      if (on && shaded) shade.show(); else shade.hide();
      if (on) inverted.hide(); else inverted.show();
    }
    customColors.on('change', syncColors);
    panel.on('change', syncColors);
    syncColors();

    // Live preview: the face as it would look with the settings as they are now, before Save.
    // The watch face's own drawing code runs here, built as WebAssembly (tools/preview/build.sh,
    // handed over by index.js). It gets the settings the way the watch does on Save and draws a
    // frame; the page shows it, redrawn on every change and every second. Only the system-font
    // text (7-segment indicator labels, bezel texts the bezel font can't draw) is the phone's bold font, close to
    // the watch's. The battery, steps, heart rate and weather are sample values.
    (function () {
      var data = clayConfig.meta.userData && clayConfig.meta.userData.preview;
      if (!data || typeof WebAssembly === 'undefined' || !window.atob) return;
      var W = 200, H = 228;
      function bytes(b64) {
        var bin = atob(b64), out = new Uint8Array(bin.length);
        for (var i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
        return out;
      }
      function utf8(s) { return unescape(encodeURIComponent(s)); }  // one char per byte
      var fonts = data.fonts.map(bytes);
      var api = null;
      function heap() { return new Uint8Array(api.memory.buffer); }
      function cstring(p) {
        var u = heap(), s = '';
        while (u[p]) s += String.fromCharCode(u[p++]);
        try { return decodeURIComponent(escape(s)); } catch (e) { return s; }
      }

      // The page: a box fixed at the top, above the settings (a spacer keeps its room at the top
      // of the page). Tap to shrink it or grow it back.
      var box = document.createElement('div'), spacer = document.createElement('div');
      box.style.cssText = 'position:fixed;top:0;left:0;right:0;z-index:10;background:#333;' +
        'text-align:center;padding:.5rem 0 .4rem;border-bottom:1px solid #555';
      // Two faces: by day, and (with Night mode on) by night, each under its name.
      function pane(name) {
        var fig = document.createElement('div'), c = document.createElement('canvas'), cap = document.createElement('div');
        fig.style.cssText = 'margin:0 4px';
        c.width = W;
        c.height = H;
        c.style.cssText = 'image-rendering:pixelated;image-rendering:crisp-edges;display:block;border-radius:6px';
        cap.style.cssText = 'font-size:.7rem;color:#aaa;margin-top:.15rem';
        cap.textContent = name;
        fig.appendChild(c);
        fig.appendChild(cap);
        return { fig: fig, canvas: c, screen: c.getContext('2d'), image: c.getContext('2d').createImageData(W, H) };
      }
      var day = pane('Day'), night = pane('Night');
      var note = document.createElement('div');
      note.style.cssText = 'font-size:.7rem;color:#aaa;line-height:1.3;margin-top:.3rem';
      var row = document.createElement('div');
      row.style.cssText = 'display:flex;justify-content:center';
      row.appendChild(day.fig);
      row.appendChild(night.fig);
      box.appendChild(row);
      box.appendChild(note);
      document.body.insertBefore(box, document.body.firstChild);
      document.body.insertBefore(spacer, box.nextSibling);
      function fitSpacer() { spacer.style.height = box.offsetHeight + 'px'; }
      var small = false;
      // (Each as large as fits: up to 200 px wide, two side by side on a narrow phone.)
      function layout() {
        var two = night.fig.style.display !== 'none';
        var w = Math.min(200, Math.floor((document.documentElement.clientWidth - 24) / (two ? 2 : 1)) - 8);
        if (small) w = Math.floor(w / 2);
        [day, night].forEach(function (p) {
          p.canvas.style.width = w + 'px';
          p.canvas.style.height = Math.round(w * H / W) + 'px';
        });
        note.textContent = small ? 'Preview \u00b7 tap to enlarge'
          : 'Preview of the unsaved settings (sample readings) \u00b7 tap to shrink';
        fitSpacer();
      }
      box.addEventListener('click', function () {
        small = !small;
        layout();
      });

      // The system font: Gothic 18 bold (capitals 11px tall, 7px below the box top) and
      // Gothic 24 bold (14px, 10px below), drawn into the face's framebuffer pixel by pixel.
      var scratch = document.createElement('canvas');
      scratch.width = W;
      scratch.height = 40;
      var pen = scratch.getContext('2d', { willReadFrequently: true });
      // Gothic is narrower than the phone's sans-serif: the text is squeezed to about its width.
      var FAMILY = 'bold %spx Roboto, "Helvetica Neue", Arial, sans-serif', SQUEEZE = 0.8;
      var sizes = [0, 0];
      function setFont(big) {
        if (!sizes[big]) {
          var cap = big ? 14 : 11;
          pen.font = FAMILY.replace('%s', 100);
          var m = pen.measureText('H');
          var ascent = m.actualBoundingBoxAscent || 72;
          sizes[big] = Math.round(cap * 100 / ascent * 10) / 10;
        }
        pen.font = FAMILY.replace('%s', sizes[big]);
      }
      var env = {
        js_text: function (p, big, x, y, w, h, align, argb) {
          var text = cstring(p);
          if (w <= 0 || h <= 0) return;
          setFont(big);
          var top = big ? 10 : 7, cap = big ? 14 : 11;
          var tw = pen.measureText(text).width * SQUEEZE;
          var tx = align === 1 ? (w - tw) / 2 : align === 2 ? w - tw : 0;
          pen.clearRect(0, 0, W, 40);
          pen.fillStyle = '#fff';
          pen.textBaseline = 'alphabetic';
          pen.setTransform(SQUEEZE, 0, 0, 1, Math.round(tx), 0);
          pen.fillText(text, 0, top + cap);
          pen.setTransform(1, 0, 0, 1, 0, 0);
          var px = pen.getImageData(0, 0, Math.min(w, W), Math.min(h, 40)).data, fb = heap(), base = api.preview_fb();
          // (Gothic draws nothing above its capitals; the phone font's anti-aliasing may.)
          for (var j = top; j < Math.min(h, 40); j++) {
            for (var i = 0; i < Math.min(w, W); i++) {
              var fx = x + i, fy = y + j;
              if (fx < 0 || fx >= W || fy < 0 || fy >= H) continue;
              if (px[(j * Math.min(w, W) + i) * 4 + 3] >= 110) fb[base + fy * W + fx] = argb;
            }
          }
        },
        js_text_width: function (p, big) {
          setFont(big);
          return Math.ceil(pen.measureText(cstring(p)).width * SQUEEZE);
        },
        js_resource_size: function (id) { return fonts[id - 1] ? fonts[id - 1].length : 0; },
        js_resource_load: function (id, p, n) { heap().set(fonts[id - 1].subarray(0, n), p); }
      };

      function setTime() {
        var now = new Date(), y = now.getFullYear();
        var yday = Math.round((new Date(y, now.getMonth(), now.getDate()) - new Date(y, 0, 1)) / 864e5);
        var jan = new Date(y, 0, 1).getTimezoneOffset(), jul = new Date(y, 6, 1).getTimezoneOffset();
        var dst = now.getTimezoneOffset() < Math.max(jan, jul) ? 1 : 0;
        // "Follow watch": the phone's own 12/24-hour choice stands in for the watch's.
        var h24 = /[ap]\.?m\.?/i.test(new Date(2000, 0, 1, 13).toLocaleTimeString()) ? 0 : 1;
        api.preview_time(Math.floor(now / 1000), y, now.getMonth(), now.getDate(), now.getDay(), yday,
                         now.getHours(), now.getMinutes(), now.getSeconds(), dst, h24);
      }
      function show(p) {
        api.preview_draw();
        var fb = heap(), base = api.preview_fb(), px = p.image.data;
        for (var i = 0; i < W * H; i++) {
          var c = fb[base + i];
          px[i * 4] = ((c >> 4) & 3) * 85;
          px[i * 4 + 1] = ((c >> 2) & 3) * 85;
          px[i * 4 + 2] = (c & 3) * 85;
          px[i * 4 + 3] = 255;
        }
        p.screen.putImageData(p.image, 0, 0);
      }
      // The sun just risen (day) or just set (night), so the face draws as it would then.
      function sunFor(isNight) {
        var now = Math.floor(Date.now() / 1000), up = isNight ? 3600 : -3600, d = 86400;
        [now + up, now - up, now + d + up, now + d - up].forEach(function (t, i) { api.preview_sun(i, t); });
      }
      // Every setting, as Clay sends it on Save: switches as 1 or 0, the rest as they are.
      function send() {
        api.preview_begin();
        clayConfig.getAllItems().forEach(function (it) {
          if (!it.messageKey) return;
          var v = it.get(), str = api.preview_str(), u = heap();
          var name = it.messageKey;
          if (typeof v === 'boolean') v = v ? 1 : 0;
          if (typeof v === 'number') {
            for (var i = 0; i < name.length; i++) u[str + i] = name.charCodeAt(i);
            u[str + name.length] = 0;
            api.preview_add_int(Math.round(v));
          } else if (typeof v === 'string') {
            var s = name + '\0' + utf8(v).substring(0, 400) + '\0';
            for (var k = 0; k < s.length; k++) u[str + k] = s.charCodeAt(k);
            api.preview_add_str();
          }
        });
        api.preview_send();
      }
      function update() {
        setTime();
        var nightOn = !!item('NightMode').get();
        night.fig.style.display = nightOn ? '' : 'none';
        sunFor(false);
        send();
        show(day);
        if (nightOn) {
          sunFor(true);
          send();
          show(night);
        }
        layout();
      }

      WebAssembly.instantiate(bytes(data.wasm), { env: env }).then(function (result) {
        api = result.instance.exports;
        setTime();
        api.preview_init();
        update();
        clayConfig.getAllItems().forEach(function (it) {
          if (it.messageKey) it.on('change', update);
        });
        // Text boxes: as they are typed in, too.
        Array.prototype.forEach.call(document.querySelectorAll('input[type=text]'), function (el) {
          el.addEventListener('input', update);
        });
        // (Redrawn as the minute turns.)
        var minute = -1;
        setInterval(function () {
          var m = new Date().getMinutes();
          if (m !== minute) minute = m, update();
        }, 1000);
      }).catch(function (e) {
        note.textContent = 'Preview unavailable: ' + e;
      });
    })();

    // Reset: every setting goes back to the defaultValue declared in config.js;
    // the user then taps Save. The change events above keep hidden fields in sync.
    // It takes two taps within a few seconds, so a stray tap does nothing. (A confirm()
    // dialog is not used because the Pebble app's page view may not show one.)
    var button = clayConfig.getItemById('resetDefaults');
    var armed = null;
    function disarm() {
      if (armed) { clearTimeout(armed); armed = null; }
      button.set('Reset to defaults');
    }
    button.on('click', function () {
      if (!armed) {
        button.set('Tap again to confirm');
        armed = setTimeout(disarm, 4000);
        return;
      }
      disarm();
      clayConfig.getAllItems().forEach(function (it) {
        if (it.messageKey && it.config.defaultValue !== undefined) it.set(it.config.defaultValue);
      });
    });
  });
};
