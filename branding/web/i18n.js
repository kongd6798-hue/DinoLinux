/* DinoLinux - i18n runtime for web pages and mockups.
 *
 * Reads the real catalogues in i18n/locales/<language>/messages.json.
 * No strings in the markup: the text comes from data-i18n="group.key".
 *
 * Usage:
 *   <script src="../../web/i18n.js"></script>
 *   <h1 data-i18n="installer.welcome_title"></h1>
 *   <input data-i18n-placeholder="mockup.keyboard_hint">
 *   <div data-i18n="installer.timezone_detected"
 *        data-i18n-vars='{"zone":"Europe/Rome"}'></div>
 *
 * Language: ?lang=it_IT, then localStorage "dino.lang", then
 * navigator.language, then en_US. A missing key falls back to English. If it
 * is missing there too, the key is shown: a visible error, never an empty
 * string.
 *
 * Special attributes:
 *   data-dino-languages   <select> with all languages (native name)
 *   data-dino-countries   <select> with the countries (names via Intl.DisplayNames)
 *   data-dino-tz          <select> with all IANA zones
 *   data-dino-tz-search   <input> that filters the select given by for=
 *   data-dino-tz-note     element that receives the detected zone
 *   data-dino-clock       local clock
 *   data-dino-date        local long date
 */
(function () {
  'use strict';

  var script = document.currentScript;
  var I18N_ROOT = new URL('../../../i18n/', script.src);
  var DEFAULT = 'en_US';
  var STORAGE = 'dino.lang';

  var available = [];
  var messages = {};
  var english = {};
  var meta = { locale: DEFAULT, dir: 'ltr', formats: {} };
  var lang = DEFAULT;
  var readyResolve;
  var ready = new Promise(function (resolve) { readyResolve = resolve; });

  function fetchJson(url) {
    return fetch(url, { cache: 'no-cache' }).then(function (res) {
      if (!res.ok) throw new Error(res.status + ' ' + url);
      return res.json();
    });
  }

  function normalize(tag) {
    if (!tag) return null;
    var t = String(tag).replace(/-/g, '_');
    var exact = available.filter(function (item) { return item.locale === t; })[0];
    if (exact) return exact.locale;
    var base = t.split('_')[0].toLowerCase();
    var same = available.filter(function (item) {
      return item.locale.split('_')[0].toLowerCase() === base;
    })[0];
    return same ? same.locale : null;
  }

  // The installer always starts in English. The browser language does not
  // count: only the explicit choice (?lang= or the last saved choice) does.
  function chosenLanguage() {
    var fromUrl = null;
    try {
      fromUrl = new URLSearchParams(location.search).get('lang');
    } catch (err) { /* old browser */ }
    var stored = null;
    try { stored = localStorage.getItem(STORAGE); } catch (err) { /* private mode */ }
    return normalize(fromUrl) || normalize(stored) || DEFAULT;
  }

  function merge(base, over) {
    var out = {};
    Object.keys(base).forEach(function (group) {
      if (group === '_meta') return;
      out[group] = Object.assign({}, base[group], over[group] || {});
    });
    Object.keys(over).forEach(function (group) {
      if (group !== '_meta' && !out[group]) out[group] = over[group];
    });
    return out;
  }

  function value(key) {
    var parts = key.split('.');
    var group = messages[parts[0]];
    if (!group) return key;
    var text = group[parts.slice(1).join('.')];
    return typeof text === 'string' && text !== '' ? text : key;
  }

  function format(key, vars) {
    var text = value(key);
    if (!vars) return text;
    Object.keys(vars).forEach(function (name) {
      text = text.split('{' + name + '}').join(vars[name]);
    });
    return text;
  }

  function varsOf(el) {
    var raw = el.getAttribute('data-i18n-vars');
    if (!raw) return null;
    try { return JSON.parse(raw); } catch (err) { return null; }
  }

  function apply() {
    document.documentElement.lang = lang.replace('_', '-');
    document.documentElement.dir = meta.dir || 'ltr';

    document.querySelectorAll('[data-i18n]').forEach(function (el) {
      el.textContent = format(el.getAttribute('data-i18n'), varsOf(el));
    });
    document.querySelectorAll('[data-i18n-placeholder]').forEach(function (el) {
      el.setAttribute('placeholder', format(el.getAttribute('data-i18n-placeholder')));
    });
    document.querySelectorAll('[data-i18n-aria-label]').forEach(function (el) {
      el.setAttribute('aria-label', format(el.getAttribute('data-i18n-aria-label')));
    });
    document.querySelectorAll('[data-i18n-title]').forEach(function (el) {
      el.setAttribute('title', format(el.getAttribute('data-i18n-title')));
    });
    document.querySelectorAll('[data-dino-clock]').forEach(paintClock);
    document.querySelectorAll('[data-dino-date]').forEach(paintDate);
  }

  function intlLocale() {
    return lang.replace('_', '-');
  }

  function paintClock(el) {
    var now = new Date();
    try {
      el.textContent = new Intl.DateTimeFormat(intlLocale(), {
        hour: '2-digit', minute: '2-digit'
      }).format(now);
    } catch (err) {
      el.textContent = String(now.getHours()).padStart(2, '0') + ':' +
        String(now.getMinutes()).padStart(2, '0');
    }
  }

  function paintDate(el) {
    var now = new Date();
    try {
      el.textContent = new Intl.DateTimeFormat(intlLocale(), {
        weekday: 'long', day: 'numeric', month: 'long', year: 'numeric'
      }).format(now);
    } catch (err) {
      el.textContent = now.toISOString().slice(0, 10);
    }
  }

  function fillLanguages() {
    document.querySelectorAll('[data-dino-languages]').forEach(function (select) {
      select.innerHTML = '';
      available.forEach(function (item) {
        var option = document.createElement('option');
        option.value = item.locale;
        option.textContent = item.native;
        option.lang = item.locale.replace('_', '-');
        if (item.locale === lang) option.selected = true;
        select.appendChild(option);
      });
      select.onchange = function () {
        setLanguage(select.value);
      };
    });
  }

  var pendingZone = null;

  function setSelect(selector, value) {
    var el = document.querySelector(selector);
    if (!el || !value) return;
    var found = false;
    Array.prototype.forEach.call(el.options, function (option) {
      if (option.value === value) found = true;
    });
    if (found) el.value = value;
  }

  // A country proposes language, keyboard, timezone and formats.
  function applyCountry(select, withZone) {
    var country = select.options[select.selectedIndex];
    if (!country) return;
    setSelect('[data-dino-keyboard]', country.dataset.keyboard);
    setSelect('[data-dino-date-format]', country.dataset.date);
    setSelect('[data-dino-time-format]', country.dataset.time);
    if (withZone === false) return;
    var tz = document.querySelector('[data-dino-tz]');
    if (tz && tz.options.length) setSelect('[data-dino-tz]', country.dataset.timezone);
    else pendingZone = country.dataset.timezone;
  }

  function fillCountries() {
    var select = document.querySelector('[data-dino-countries]');
    if (!select) return;
    fetchJson(new URL('tz/regions.json', I18N_ROOT)).then(function (data) {
      var names = null;
      try {
        names = new Intl.DisplayNames([intlLocale()], { type: 'region' });
      } catch (err) { names = null; }
      select.innerHTML = '';
      var matched = false;
      data.countries.forEach(function (country) {
        var option = document.createElement('option');
        option.value = country.code;
        option.textContent = (names && names.of(country.code)) || country.code;
        option.dataset.locale = country.locale;
        option.dataset.keyboard = country.keyboard;
        option.dataset.timezone = country.timezone;
        option.dataset.date = country.date;
        option.dataset.time = country.time;
        if (!matched && country.locale === lang) {
          option.selected = true;
          matched = true;
        }
        select.appendChild(option);
      });
      // The detected timezone wins over the country until the user changes it.
      applyCountry(select, false);
      select.onchange = function () { applyCountry(select, true); };
    }).catch(report);
  }

  var timezoneData = null;

  function fillTimezones() {
    var select = document.querySelector('[data-dino-tz]');
    if (!select) return;
    var detected = detectZone();
    var previous = select.value;
    fetchJson(new URL('tz/timezones.json', I18N_ROOT)).then(function (data) {
      timezoneData = data;
      select.innerHTML = '';
      Object.keys(data.areas).forEach(function (area) {
        var group = document.createElement('optgroup');
        group.label = area;
        data.areas[area].forEach(function (zone) {
          var option = document.createElement('option');
          option.value = zone;
          option.textContent = zone;
          if (zone === detected) option.selected = true;
          group.appendChild(option);
        });
        select.appendChild(group);
      });
      if (previous) {
        setSelect('[data-dino-tz]', previous);
      } else if (pendingZone) {
        setSelect('[data-dino-tz]', pendingZone);
        pendingZone = null;
      }
      if (!select.value) select.value = 'UTC';
      var note = document.querySelector('[data-dino-tz-note]');
      if (note) {
        note.textContent = format('installer.timezone_detected', { zone: detected });
        note.hidden = select.value !== detected;
      }
      var search = document.querySelector('[data-dino-tz-search]');
      if (search) {
        select.dataset.full = '1';
        search.oninput = function () {
          filterTimezones(select, search.value);
        };
      }
      paintLocalTime(select.value);
      select.onchange = function () {
        paintLocalTime(select.value);
        var hint = document.querySelector('[data-dino-tz-note]');
        if (hint) hint.hidden = select.value !== detected;
      };
    }).catch(report);
  }

  function detectZone() {
    try {
      var zone = new Intl.DateTimeFormat().resolvedOptions().timeZone;
      if (zone && timezoneData && timezoneData.zones.indexOf(zone) >= 0) return zone;
      return zone || 'UTC';
    } catch (err) {
      return 'UTC';
    }
  }

  function filterTimezones(select, needle) {
    var query = needle.trim().toLowerCase();
    select.querySelectorAll('optgroup').forEach(function (group) {
      var shown = 0;
      group.querySelectorAll('option').forEach(function (option) {
        var hit = !query || option.value.toLowerCase().indexOf(query) >= 0;
        option.hidden = !hit;
        if (hit) shown += 1;
      });
      group.hidden = shown === 0;
      group.disabled = shown === 0;
    });
  }

  function paintLocalTime(zone) {
    var field = document.querySelector('[data-dino-local-time]');
    if (!field) return;
    try {
      field.value = new Intl.DateTimeFormat(intlLocale(), {
        hour: '2-digit', minute: '2-digit', timeZone: zone
      }).format(new Date());
    } catch (err) {
      field.value = '--:--';
    }
  }

  // Change the language at once: new catalogue, same document. No text
  // stays in the old language and no window is reloaded.
  function setLanguage(code) {
    var next = normalize(code) || DEFAULT;
    try { localStorage.setItem(STORAGE, next); } catch (err) { /* private mode */ }
    var url = new URL(location.href);
    url.searchParams.set('lang', next);
    history.replaceState(null, '', url);
    if (next === lang) {
      apply();
      return;
    }
    fetchJson(new URL('locales/' + next + '/messages.json', I18N_ROOT))
      .then(function (local) {
        applyPack(local, next);
      })
      .catch(report);
  }

  function applyPack(local, code) {
    messages = merge(english, local);
    meta = Object.assign({}, english._meta, local._meta);
    meta.formats = Object.assign({}, english._meta.formats, local._meta.formats);
    lang = code;
    apply();
    fillLanguages();
    fillCountries();
    fillTimezones();
    refreshFrames();
  }

  // The preview page shows several mockups: each one follows the new language.
  function refreshFrames() {
    if (!document.body.hasAttribute('data-dino-iframes')) return;
    document.querySelectorAll('iframe').forEach(function (frame) {
      var src = new URL(frame.src, location.href);
      src.searchParams.set('lang', lang);
      frame.src = src.toString();
    });
  }

  function report(err) {
    if (window.console) console.error('[i18n]', err);
  }

  function start() {
    fetchJson(new URL('languages.json', I18N_ROOT)).then(function (data) {
      available = data.languages;
      lang = chosenLanguage();
      return Promise.all([
        fetchJson(new URL('locales/' + DEFAULT + '/messages.json', I18N_ROOT)),
        lang === DEFAULT ? null :
          fetchJson(new URL('locales/' + lang + '/messages.json', I18N_ROOT))
      ]);
    }).then(function (files) {
      english = files[0];
      var local = files[1] || english;
      applyPack(local, lang);
      document.dispatchEvent(new CustomEvent('dino-i18n-ready', { detail: api }));
      readyResolve(api);
    }).catch(function (err) {
      report(err);
      document.querySelectorAll('[data-i18n]').forEach(function (el) {
        el.textContent = el.getAttribute('data-i18n');
      });
      readyResolve(api);
    });
  }

  var api = {
    t: function (key, vars) { return format(key, vars); },
    setLanguage: setLanguage,
    get lang() { return lang; },
    get meta() { return meta; },
    get languages() { return available; },
    ready: ready
  };
  window.DinoI18n = api;

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', start);
  } else {
    start();
  }
})();
