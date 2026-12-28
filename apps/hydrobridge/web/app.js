// OpenBathy - HydroBridge : page web locale (T05b, A-VALIDER Q26)
// Copyright (C) 2026 Marcaurelio Franzetti - SPDX-License-Identifier: GPL-2.0-or-later
//
// Client de l'interface de commande (docs/hydrobridge/interface-commande.md, protocole 2.1) sur la WebSocket du
// service (même adresse que la page). Lecture libre ; commandes pour un appareil appairé (jeton gardé par le
// navigateur) ou pour la machine elle-même. Textes écrits en français, traduits par les tables du service
// (/lang.json?lang=en|ru) : T("texte") ou T("texte", "contexte") ; contrôlés par tools/check_lang.py. Langue de la
// page propre à chaque appareil (A-VALIDER Q45 b) : choisie dans la barre du haut et retenue par le navigateur,
// sinon celle du navigateur si HydroBridge la connaît, sinon celle du service ; donnée au service (set_language),
// qui envoie l'état, le journal et les messages d'erreur dans cette langue.
'use strict';

(function () {
  const TOKEN_KEY = 'hydrobridge.token';
  const NIGHT_KEY = 'hydrobridge.night';  // mode nuit, retenu par appareil (A-VALIDER Q45 a)
  const LANG_KEY = 'hydrobridge.lang';    // langue de la page, retenue par appareil (A-VALIDER Q45 b)
  const LANGS = [['fr', 'Français'], ['en', 'English'], ['ru', 'Русский']];
  const CLIENT_KEY = 'hydrobridge.client';
  const SEARCH_KEY = 'hydrobridge.search';  // réglage de la recherche d'objets (T19k), retenu par appareil
  const RETRY_MS = 2000;

  // ------------------------------------------------------------------ traduction
  let lang = 'fr';
  let table = {};
  function T(fr, ctx) {
    if (lang === 'fr') return fr;
    const k = ctx ? ctx + '|' + fr : fr;
    return Object.prototype.hasOwnProperty.call(table, k) ? table[k] : fr;
  }
  function F(tpl, ...args) { return tpl.replace(/\{(\d+)\}/g, (m, n) => (n < args.length ? String(args[n]) : m)); }
  function translateStatic() {
    document.documentElement.lang = lang;
    for (const e of document.querySelectorAll('[data-t]')) e.textContent = T(e.dataset.t, e.dataset.c);
    const ls = document.getElementById('langSel');
    if (ls) ls.title = T('Langue de cette page');
    echo.built = false;  // échogramme : textes des bandes refaits
  }
  let tableLang = '';  // langue de `table`
  function loadLang(code) {
    if (code === lang && (code === 'fr' || tableLang === code)) return;
    if (code === 'fr') { lang = 'fr'; translateStatic(); renderAll(); return; }
    fetch('lang.json?lang=' + encodeURIComponent(code), { cache: 'no-store' }).then((r) => r.json()).then((j) => {
      if (j.table !== code) return;
      table = j.t || {};
      tableLang = code;
      lang = code;
      translateStatic();
      renderAll();
    }).catch(() => {});
  }
  // langue voulue pour cette page : choix retenu, sinon langue du navigateur connue, sinon celle du service
  function wantedLang(serviceLang) {
    const known = (c) => LANGS.some((x) => x[0] === c);
    const kept = load(LANG_KEY);
    if (kept && known(kept)) return kept;
    for (const l of navigator.languages || [navigator.language || '']) {
      const c = String(l).slice(0, 2).toLowerCase();
      if (known(c)) return c;
    }
    return serviceLang && known(serviceLang) ? serviceLang : 'fr';
  }
  function applyLang(code) {
    loadLang(code);
    const sel = document.getElementById('langSel');
    if (sel) sel.value = code;
    if (connected) call('set_language', { language: code });  // état et journal renvoyés dans cette langue
  }

  // ------------------------------------------------------------------ petits outils
  function el(tag, attrs, ...kids) {
    const e = document.createElement(tag);
    for (const [k, v] of Object.entries(attrs || {})) {
      if (v === undefined || v === null || v === false) continue;
      if (k === 'class') e.className = v;
      else if (k.startsWith('on')) e.addEventListener(k.slice(2), v);
      else if (k === 'value') e.value = v;
      else if (v === true) e.setAttribute(k, '');
      else e.setAttribute(k, v);
    }
    for (const c of kids.flat(Infinity)) if (c !== null && c !== undefined && c !== false) e.append(c);
    return e;
  }
  const $ = (id) => document.getElementById(id);
  function numFmt(v, digits) {
    return new Intl.NumberFormat(lang, { maximumFractionDigits: digits === undefined ? 0 : digits }).format(v);
  }
  // valeur d'un champ : virgule décimale en français, jamais de séparateur de milliers (ports)
  function fieldFmt(v) {
    return new Intl.NumberFormat(lang, { maximumFractionDigits: 3, useGrouping: false }).format(v);
  }
  function bytesFmt(b) {
    if (b === undefined || b < 0) return '—';
    if (b >= 1e9) return numFmt(b / 1e9, 1) + ' ' + T('Go');
    return numFmt(b / 1e6, 1) + ' ' + T('Mo');
  }
  function durFmt(us) {
    let s = Math.max(0, Math.floor(us / 1e6));
    const h = Math.floor(s / 3600); s -= h * 3600;
    const m = Math.floor(s / 60); s -= m * 60;
    return String(h).padStart(2, '0') + ':' + String(m).padStart(2, '0') + ':' + String(s).padStart(2, '0');
  }
  function dateFmt(us, withDate) {
    const d = new Date(us / 1000);
    return withDate ? d.toLocaleString(lang, { day: '2-digit', month: '2-digit', hour: '2-digit', minute: '2-digit' })
      : d.toLocaleTimeString(lang);
  }
  function parseNum(s) { return parseFloat(String(s).replace(',', '.')); }
  function randomId() {
    const b = new Uint8Array(16);
    crypto.getRandomValues(b);
    b[6] = (b[6] & 0x0f) | 0x40;
    b[8] = (b[8] & 0x3f) | 0x80;
    const h = Array.from(b, (x) => x.toString(16).padStart(2, '0')).join('');
    return h.slice(0, 8) + '-' + h.slice(8, 12) + '-' + h.slice(12, 16) + '-' + h.slice(16, 20) + '-' + h.slice(20);
  }
  function store(k, v) { try { if (v === null) localStorage.removeItem(k); else localStorage.setItem(k, v); } catch (e) { /* stockage refusé */ } }
  function load(k) { try { return localStorage.getItem(k); } catch (e) { return null; } }

  // ------------------------------------------------------------------ état de la page
  let ws = null;
  let connected = false;
  let everConnected = false;
  let reqNext = 1;
  const pending = new Map();
  let st = null;            // dernier message state
  let log = [];             // messages du service, le plus ancien d'abord
  let who = { authorized: false, local: false, device: '', name: '' };
  let devices = [];
  let config = null;        // configuration reçue
  let noHeaveSince = null;  // connexion Signal K active sans pilonnement depuis (ms, A-VALIDER Q44 b)
  let model = null;         // configuration en cours de modification
  let dirty = false;
  let editing = -1;         // connexion en cours de modification (-1 : aucune)
  let saveMsg = null;       // { ok: bool, text, errors }
  let devMsg = null;
  let tab = 'status';
  const clientId = load(CLIENT_KEY) || randomId();
  store(CLIENT_KEY, clientId);

  function send(o) { if (ws && connected) ws.send(JSON.stringify(o)); }
  function call(type, extra) {
    return new Promise((resolve) => {
      if (!connected) { resolve({ type: 'error', code: 'failed', message: T('Connexion à HydroBridge perdue — nouvel essai…') }); return; }
      const req = reqNext++;
      pending.set(req, resolve);
      send(Object.assign({ type, proto: '2.1', req }, extra || {}));
    });
  }

  // ------------------------------------------------------------------ connexion
  function connect() {
    ws = new WebSocket((location.protocol === 'https:' ? 'wss://' : 'ws://') + location.host + '/v2');
    ws.onopen = () => {
      connected = true;
      everConnected = true;
      send({ type: 'hello', proto: '2.0', from: 'page', version: '1', client: clientId,
             subscribe: ['status', 'state', 'config', 'cursor'] });
      const token = load(TOKEN_KEY);
      const after = () => {
        refreshWho();
        call('get_state').then((m) => { onState(m); applyLang(wantedLang(m.language)); });
        call('get_config').then(onConfig);
        if (tab === 'exports') exportsOpen();
        if (tab === 'echogram') echoOpen();  // échogramme ouvert avant la connexion (adresse #echogram)
      };
      if (token) call('auth', { token }).then((r) => { if (r.type !== 'auth_ok') store(TOKEN_KEY, null); after(); });
      else after();
      renderHeader();
    };
    ws.onmessage = (ev) => {
      let m;
      try { m = JSON.parse(ev.data); } catch (e) { return; }
      if (m.req !== undefined && pending.has(m.req)) {
        const f = pending.get(m.req);
        pending.delete(m.req);
        f(m);
        return;
      }
      if (m.type === 'state') onState(m);
      else if (m.type === 'log') { log.push(m); if (log.length > 200) log.shift(); renderLog(); }
      else if (m.type === 'config') onConfig(m);
      else if (m.type === 'cursor') echoShared(m);
      else if (m.type === 'contacts_changed') contactsLoad();
      else if (m.type === 'seabed_changed') seabedLoad();
      else if (m.type === 'contact_request') mapRequest(m);
      else if (m.type === 'contact_request_end') { if (mapReq === m.id) mapEnd(); }
    };
    ws.onclose = () => {
      connected = false;
      for (const f of pending.values()) f({ type: 'error', code: 'failed', message: '' });
      pending.clear();
      renderHeader();
      setTimeout(connect, RETRY_MS);
    };
  }

  function refreshWho() {
    return call('whoami').then((r) => {
      if (r.type !== 'whoami') return;
      who = r;
      if (tab === 'exports') csbLoad();
      if (who.authorized) call('devices').then((d) => { if (d.type === 'devices') { devices = d.devices; renderDevices(); } });
      renderAll();
      if (who.authorized) call('contact_ready').then(() => { if (mapAsked) { const id = mapAsked; mapAsked = ''; mapTake(id); } });
    });
  }

  function onState(m) {
    if (m.type !== 'state') return;
    st = m;
    if (m.log) log = m.log.slice();
    renderHeader();
    renderStatus();
  }

  function onConfig(m) {
    if (m.type !== 'config') return;
    config = m.config;
    if (!dirty) { model = JSON.parse(JSON.stringify(config)); renderSettings(); }
    renderStatus();  // l'état montre des alertes qui dépendent des sondeurs réglés
  }

  // ------------------------------------------------------------------ bandeau
  function canCommand() { return connected && who.authorized; }

  function renderHeader() {
    $('version').textContent = st ? st.hb_version : '';
    const rec = $('rec');
    const btn = $('recBtn');
    if (st && st.recording) {
      rec.className = 'rec on';
      rec.textContent = '● ' + T('Enregistrement') + ' ' + durFmt(st.now - st.session_start);
      btn.textContent = T('Fin');
    } else {
      rec.className = 'rec';
      rec.textContent = '○ ' + T('En attente');
      btn.textContent = T('Début');
    }
    btn.hidden = !canCommand() || !st;
    $('simBanner').hidden = !(st && st.simulated);
    $('roBanner').hidden = !connected || who.authorized;
    $('lostBanner').hidden = connected || !everConnected;
    for (const b of document.querySelectorAll('.tab')) b.classList.toggle('active', b.dataset.tab === tab);
  }

  $('recBtn').addEventListener('click', () => {
    if (!st) return;
    if (st.recording) {
      if (!confirm(T("Arrêter l'enregistrement ?"))) return;
      call('record_stop').then(showCmdError);
    } else {
      call('record_start').then(showCmdError);
    }
  });
  function showCmdError(r) { if (r.type === 'error' && r.message) alert(r.message); }

  for (const b of document.querySelectorAll('.tab')) b.addEventListener('click', () => showTab(b.dataset.tab));
  $('roPair').addEventListener('click', () => showTab('devices'));
  function showTab(t) {
    const asked = EV.contactHash('#' + t);  // adresse ouverte par BathyView (T19k)
    if (asked) {
      t = 'echogram';
      if (connected && who.authorized) mapTake(asked); else mapAsked = asked;  // après l'appairage si besoin
    }
    if (!['status', 'echogram', 'exports', 'settings', 'devices'].includes(t)) t = 'status';
    tab = t;
    if (location.hash !== '#' + t) history.replaceState(null, '', '#' + t);
    for (const s of document.querySelectorAll('.view')) s.hidden = s.id !== t;
    renderHeader();
    if (t === 'echogram') echoOpen();
    if (t === 'exports') exportsOpen();
  }

  // ------------------------------------------------------------------ onglet État
  function kv(rows) { return el('dl', null, rows.map(([k, v]) => [el('dt', null, k), el('dd', null, v)])); }

  function renderStatus() {
    if (!st) return;
    const err = $('svcError');
    err.hidden = !st.error;
    err.textContent = st.error || '';

    const r = $('cardRec');
    r.replaceChildren(el('h2', null, T('Enregistrement')));
    if (!st.session) {
      r.append(el('p', { class: 'muted' }, T('Aucun enregistrement')));
    } else {
      const rows = [[T('Session'), st.session.slice(0, 8)], [T('Début', 'carte'), dateFmt(st.session_start, true)]];
      if (st.recording) rows.push([T('Durée'), durFmt(st.now - st.session_start)]);
      rows.push([T('Taille'), bytesFmt(st.raw.bytes)], [T('Place libre'), bytesFmt(st.raw.free_bytes)],
                [T('Fichiers'), F(T('{0} fermés'), numFmt(st.raw.files_closed))]);
      r.append(kv(rows));
    }

    const s = $('cardSources');
    s.replaceChildren(el('h2', null, T('Sources')));
    if (st.sources.length) {
      const states = { waiting: T('en attente'), active: T('active'), lost: T('perdue') };
      const body = [];
      for (const x of st.sources) {
        body.push(el('tr', { class: x.state === 'lost' ? 'lost' : '' },
          el('td', null, x.name), el('td', null, x.transport || ''), el('td', null, states[x.state] || x.state),
          el('td', { class: 'num' }, numFmt(x.sentences)), el('td', { class: 'num' }, numFmt(x.bad_checksum)),
          el('td', { class: 'num' }, numFmt(x.losses))));
        if (x.state === 'lost' && x.reason)
          body.push(el('tr', null, el('td', { colspan: 6, class: 'reason' }, F(T('motif : {0}'), x.reason) +
                                       (x.detail ? ' (' + x.detail + ')' : ''))));
        if (x.n2k) body.push(el('tr', null, el('td', { colspan: 6, class: 'n2k' }, n2kBlock(x))));
        if (x.signalk) body.push(el('tr', null, el('td', { colspan: 6, class: 'n2k' }, signalKBlock(x))));
        if (x.ping) body.push(el('tr', null, el('td', { colspan: 6, class: 'n2k' }, pingBlock(x))));
      }
      s.append(el('table', null,
        el('thead', null, el('tr', null, el('th', null, T('Nom')), el('th', null, T('Transport')),
          el('th', null, T('État', 'colonne')), el('th', { class: 'num' }, T('Phrases')),
          el('th', { class: 'num' }, T('Sommes fausses')), el('th', { class: 'num' }, T('Pertes')))),
        el('tbody', null, body)));
    }

    const f = $('cardForward');
    f.replaceChildren(el('h2', null, T('Renvoi vers OpenCPN')));
    const fw = st.forward;
    if (!fw.enabled) {
      f.append(el('p', { class: 'muted' }, T('inactif')));
    } else {
      f.append(kv([[T('Destination'), fw.destination], [T('Renvoyées'), numFmt(fw.sent)],
                   [T('Écartées'), numFmt(fw.filtered + fw.bad_checksum)],
                   [T('Abandonnées'), el('span', { class: fw.dropped ? 'warn' : '' }, numFmt(fw.dropped))],
                   [T('Erreurs'), el('span', { class: fw.send_errors ? 'warn' : '' },
                                      numFmt(fw.send_errors) + (fw.last_error ? ' (' + fw.last_error + ')' : ''))]]));
    }

    // connexions NMEA 2000, Signal K, SocketCAN : jamais renvoyées (A-VALIDER Q36 d, Q42 e, Q43 d)
    // sonars au protocole Ping (T19c) à part : OpenCPN ne les lit pas du tout (A-VALIDER Q59 a)
    const notFwd = st.sources.filter((x) => x.forwarded === false && !x.ping).map((x) => x.name);
    const sonars = st.sources.filter((x) => x.forwarded === false && x.ping).map((x) => x.name);
    if (sonars.length)
      f.append(el('p', { class: 'muted' }, F(T('Sonars non renvoyés : {0} (OpenCPN ne lit pas le protocole Ping)'),
                                             sonars.join(', '))));
    if (notFwd.length)
      f.append(el('p', { class: 'muted' }, F(T('Non renvoyées : {0} — OpenCPN lit lui-même la passerelle, le serveur Signal K ou le bus CAN'),
                                             notFwd.join(', '))));

    const l = $('cardLive');
    l.replaceChildren(el('h2', null, T('Direct (BathyView)')));
    const rows = [[T('Appareils connectés'), numFmt(st.live.clients)], [T('Sondes produites'), numFmt(st.live.soundings)]];
    for (const x of st.live.streams)
      rows.push([T('Flux'), x.sensor.replace(/^Sondeur (.+)$/, (m, n) => F(T('Sondeur {0}'), n)) + ' ' + numFmt(x.rate_hz, 1) + ' ' + T('Hz') +
                 (x.simulated ? ' [' + T('simulé') + ']' : '') + ' · ' + T('refusées (ordre)') + ' ' +
                 numFmt(x.order_refused)]);
    l.append(kv(rows));
    if (st.live.nav) l.append(el('p', null, navLine(st.live.nav)));
    // A-VALIDER Q44 b : connexion Signal K active, pilonnement « automatique », aucune source de pilonnement
    // depuis 30 s (signalk-server ne convertit pas le PGN 127252)
    const skActive = st.sources.some((x) => x.signalk && x.state === 'active');
    const heaveAuto = !(config && config.attitude && config.attitude.heave === 'none');
    const nav = st.live.nav;
    if (skActive && heaveAuto && nav && !nav.heave && !nav.pashr_variant_missing) {
      if (noHeaveSince === null) noHeaveSince = Date.now();
    } else {
      noHeaveSince = null;
    }
    if (noHeaveSince !== null && Date.now() - noHeaveSince >= 30000)
      l.append(el('p', { class: 'warn' }, T("Pilonnement : aucun — le serveur Signal K ne le transmet pas ; pour l'avoir, lisez aussi la dorsale NMEA 2000 (passerelle ou SocketCAN)")));
    // horloge, latences et écarts entre chemins (T10b, A-VALIDER Q37 a, b, e)
    if (st.live.clock) {
      const ck = st.live.clock;
      l.append(el('p', { class: ck.reference === 'gnss' ? '' : 'warn' }, clockLine(ck)));
    }
    // GNSS (T11, A-VALIDER Q39 f) : estime en couleur d'alerte ; positions écartées seulement s'il y en a
    const g = st.live.gnss;
    if (g) {
      l.append(el('p', { class: g.dr ? 'warn' : '' }, gnssLine(g)));
      const d = g.discarded || { jumps: 0, frozen: 0 };
      const parts = [];
      if (d.jumps) parts.push(F(d.jumps > 1 ? T('{0} sauts') : T('{0} saut'), numFmt(d.jumps)));
      if (d.frozen) parts.push(F(d.frozen > 1 ? T('{0} positions figées') : T('{0} position figée'), numFmt(d.frozen)));
      if (parts.length) l.append(el('p', null, F(T('Positions écartées : {0}'), parts.join(', '))));
    }
    const lat = st.live.latency_s ? latencyLine(st.live.latency_s) : '';
    if (lat) l.append(el('p', null, F(T('Latences : {0}'), lat)));
    for (const po of st.live.path_offsets || [])
      l.append(el('p', null, F(T('{0} en avance de {1} s sur {2}'), sounderName(po.ahead, true),
                                fixedFmt(po.offset_s, 2), sounderName(po.behind, true))));
    renderLog();
  }

  // nombre à `digits` décimales fixes, signe toujours écrit si `signed` (« +2,1 », « −2,0 »)
  function fixedFmt(v, digits, signed) {
    return new Intl.NumberFormat(lang, { minimumFractionDigits: digits, maximumFractionDigits: digits,
                                         signDisplay: signed ? 'always' : 'auto' }).format(v);
  }
  // « Horloge : GNSS (n2k, PGN 126992) — ordinateur +2,1 s — saut de −2,0 s à 10:03:20 » ; l'écart du PC n'est
  // écrit qu'au-delà de 2 s (Q37 a) ; sans heure GNSS : « Horloge : ordinateur (aucune heure GNSS reçue) » (Q37 e)
  function clockLine(ck) {
    if (ck.reference !== 'gnss') return T('Horloge : ordinateur (aucune heure GNSS reçue)');
    let t = F(T('Horloge : GNSS ({0}, {1})'), ck.connection || '?', ck.sentence);
    if (ck.pc_minus_gnss_s !== null && Math.abs(ck.pc_minus_gnss_s) > 2)
      t += ' — ' + F(T('ordinateur {0} s'), fixedFmt(ck.pc_minus_gnss_s, 1, true));
    for (const j of ck.jumps)
      t += ' — ' + F(j.source_changed ? T('source changée, saut de {0} s à {1}') : T('saut de {0} s à {1}'),
                     fixedFmt(j.step_s, 1, true), dateFmt(j.utc_us, false));
    return t;
  }
  // code fix (contrat C2 § 2 bis)
  function fixName(c) {
    return [T('aucun fix'), T('autonome'), T('DGNSS'), T('précis'), T('RTK fixe'), T('RTK flottant'), T('estime'),
            T('manuel'), T('simulateur')][c] || F(T('code {0}'), String(c));
  }
  // « GNSS : HS75 (n2k, PGN 129029) — RTK fixe, 18 satellites, HDOP 0,7 — 2 récepteurs » ;
  // « GNSS : HS75 (n2k) — à l'estime du récepteur depuis 12 s (sondes rejetées après 10 s) » ;
  // « GNSS : aucun fix depuis 4 s — estime de HydroBridge (route 87°, 3,1 m/s) » (Q39 f)
  function gnssLine(g) {
    const name = g.model || g.device;
    const age = g.dr ? fixedFmt(g.dr.age_s, 0) : '';
    if (g.dr && g.dr.by === 'hydrobridge')
      return F(T('GNSS : aucun fix depuis {0} s — estime de HydroBridge (route {1}°, {2} m/s)'), age,
               fixedFmt(g.dr.cog_deg, 0), fixedFmt(g.dr.speed_ms, 1));
    if (g.dr)
      return F(T("GNSS : {0} ({1}) — à l'estime du récepteur depuis {2} s (sondes rejetées après {3} s)"), name,
               g.connection, age, fixedFmt(g.dr_max_s, 0));
    const q = [fixName(g.fix)];
    if (g.satellites !== null) q.push(F(T('{0} satellites'), numFmt(g.satellites)));
    if (g.hdop !== null) q.push(F(T('HDOP {0}'), fixedFmt(g.hdop, 1)));
    let t = F(T('GNSS : {0} ({1}, {2}) — {3}'), name, g.connection, g.sentence, q.join(', '));
    if (g.receivers > 1) t += ' — ' + F(T('{0} récepteurs'), numFmt(g.receivers));
    return t;
  }
  // sondeur NMEA 2000 (connexion/adresse sur une connexion NMEA 2000) : « Sondeur 35 », « Sondeur 35 (N2K) »
  // (Q37 b, e) ; NMEA 0183 : sa clé (« nmea/SD »)
  function sounderName(key, bus) {
    const i = key.lastIndexOf('/');
    const c = config && i > 0 ? (config.connections || []).find((x) => x.name === key.slice(0, i)) : null;
    if (!c || !isN2k(c)) return key;
    return F(T('Sondeur {0}'), key.slice(i + 1)) + (bus ? ' (' + T('N2K') + ')' : '');
  }
  // « Sondeur 35 0,20 s · nmea/SD 0,20 s · n2k (navigation) 0,05 s » ; vide si aucune latence (comme `info`)
  function latencyLine(lat) {
    const parts = [];
    for (const [k, v] of Object.entries(lat.sounders || {})) parts.push(sounderName(k, false) + ' ' + fixedFmt(v, 2) + ' s');
    for (const [k, v] of Object.entries(lat.connections || {}))
      parts.push(F(T('{0} (navigation) {1} s'), k, fixedFmt(v, 2)));
    return parts.join(' · ');
  }

  function formatText(f) {
    return { nmea0183: T('NMEA 0183'), yd_raw: T('NMEA 2000 — Yacht Devices RAW'),
             actisense_n2k_ascii: T('NMEA 2000 — Actisense ASCII'),
             actisense_ngt1: T('NMEA 2000 — Actisense NGT-1 (binaire)'),
             ping1d: T('Sonar — Ping 1D (protocole Ping)'),
             omniscan450: T('Sonar — Omniscan 450 SS (protocole Ping)') }[f] || f;
  }
  // Sonar au protocole Ping (T19c) : découpage des trames, messages, derniers pings
  function pingBlock(x) {
    const p = x.ping;
    const parts = [el('div', { class: p.bad_checksum || p.lost_bytes || p.cut || p.unreadable ? 'warn' : '' },
      el('b', null, formatText(x.format)), p.simulated ? ' [' + T('simulé') + ']' : null, ' · ',
      F(T('{0} trames · {1} sommes fausses · {2} octets perdus · {3} resynchronisations · {4} messages inconnus'),
        numFmt(p.frames), numFmt(p.bad_checksum), numFmt(p.lost_bytes), numFmt(p.resyncs), numFmt(p.unknown)))];
    const info = [];
    if (p.device) info.push(F(T('appareil de type {0}, logiciel {1}'), p.device.type, p.device.firmware));
    if (p.protocol) info.push(F(T('protocole {0}'), p.protocol));
    if (p.text) info.push('« ' + p.text + ' »');
    if (info.length) parts.push(el('p', { class: 'muted' }, info.join(' · ')));
    if (x.format === 'ping1d')
      parts.push(el('p', null, F(T('{0} pings · dernière distance : {1} (confiance {2} %)'), numFmt(p.echo_pings),
        p.last_distance_m === null ? T('pas de fond') : fixedFmt(p.last_distance_m, 2) + ' m',
        p.last_confidence < 0 ? '—' : String(p.last_confidence))));
    else
      parts.push(el('p', null, F(T('{0} pings (deux bords) · {1} incomplets · portée {2} m, {3} points par bord'),
        numFmt(p.side_pings), numFmt(p.side_incomplete), fixedFmt(p.last_range_m, 1), numFmt(p.last_side_samples))));
    if (p.messages.length)
      parts.push(el('p', { class: 'pgns' }, F(T('Messages reçus : {0}'),
        p.messages.map((m) => (m.name || String(m.id)) + ' ' + numFmt(m.count)).join(', '))));
    return parts;
  }
  // appareil NMEA 2000 vu sur la dorsale : connexion et adresse (null si inconnu)
  function n2kDevice(conn, address) {
    if (!st || address === null || address === undefined) return null;
    const x = st.sources.find((s) => s.name === conn);
    return x && x.n2k ? x.n2k.devices.find((d) => d.address === address) || null : null;
  }
  // Connexion NMEA 2000 (T09b, A-VALIDER Q36 e) : compteurs, appareils vus (adresse, modèle, PGN reçus)
  function n2kBlock(x) {
    const n = x.n2k;
    // ligne en couleur d'alerte s'il y a des fast-packets incomplets ou des unités illisibles
    const parts = [el('div', { class: n.incomplete || n.unreadable ? 'warn' : '' },
      el('b', null, formatText(x.format)), ' · ',
      F(T('{0} messages · {1} fast-packets incomplets · {2} illisibles'), numFmt(n.messages), numFmt(n.incomplete),
        numFmt(n.unreadable)))];
    const keys = config ? (config.sounders || []).map((s) => s.key) : [];
    if (!n.devices.length) {
      parts.push(el('p', { class: 'muted' }, T('Aucun appareil vu sur la dorsale')));
    } else {
      const rows = n.devices.map((d) => el('tr', null,
        el('td', { class: 'num' }, String(d.address)),
        el('td', null, (d.model || T('modèle inconnu')) + (d.simulated ? ' [' + T('simulé') + ']' : '')),
        el('td', { class: 'pgns' }, d.pgns.map((p) => p.pgn).join(', '))));
      parts.push(el('table', { class: 'devs' },
        el('thead', null, el('tr', null, el('th', { class: 'num' }, T('Adresse')), el('th', null, T('Modèle')),
          el('th', null, T('PGN reçus')))),
        el('tbody', null, rows)));
    }
    // adresse changée (Address Claim) alors qu'un sondeur est réglé à l'ancienne : réglages à reporter (Q36 c)
    for (const d of n.devices)
      if (d.moved_from !== null && d.moved_from !== undefined && keys.includes(x.name + '/' + d.moved_from))
        parts.push(el('p', { class: 'warn' }, F(T('appareil {0} passé de {1} à {2} : réglages à reporter'),
                                                 d.model || T('modèle inconnu'), d.moved_from, d.address)));
    return parts;
  }

  // sources ignorées d'une connexion (réglages enregistrés, A-VALIDER Q42 c bis 3)
  function ignoredOf(name) {
    const c = config ? (config.connections || []).find((x) => x.name === name) : null;
    return c && Array.isArray(c.ignore) ? c.ignore : [];
  }
  // Connexion Signal K (T12, A-VALIDER Q42 c) : serveur, sources vues (`$source`), origine et chemins reçus
  function signalKBlock(x) {
    const k = x.signalk;
    const ign = ignoredOf(x.name);
    const parts = [el('div', { class: k.unreadable ? 'warn' : '' }, el('b', null, T('Signal K')),
      k.server ? ' · ' + k.server : null, ' · ', F(T('{0} messages illisibles'), numFmt(k.unreadable)))];
    if (!k.sources.length) {
      parts.push(el('p', { class: 'muted' }, T('Aucune source vue sur le serveur')));
    } else {
      const rows = k.sources.map((s) => el('tr', { class: ign.includes(s.source) ? 'muted' : '' },
        el('td', null, s.source + (ign.includes(s.source) ? ' [' + T('ignorée') + ']' : '')),
        el('td', null, s.origin || ''),
        el('td', { class: 'pgns' }, s.paths.map((p) => p.path.replace(/^(navigation|environment)\./, '')).join(', '))));
      parts.push(el('table', { class: 'devs' },
        el('thead', null, el('tr', null, el('th', null, T('Source')), el('th', null, T('Origine')),
          el('th', null, T('Chemins reçus')))),
        el('tbody', null, rows)));
    }
    return parts;
  }

  // « Cap : HDT (nmea, 10 Hz) — Assiette : $PASHR SBG (nmea, 10 Hz) — Pilonnement : aucun » (Q34 f) ;
  // NMEA 2000 : « Cap : PGN 127250 (n2k, HS75, 10 Hz) » (Q36 e)
  function navLine(n) {
    const variants = { novatel: 'NovAtel', sbg: 'SBG', sbg_wassp: 'SBG WASSP' };
    const one = (x, heave) => {
      if (!x) return heave && n.pashr_variant_missing ? T('variante de $PASHR à choisir') : T('aucun');
      let name = x.sentence;
      if (name === 'COG') name = T('route fond');
      else if (name === 'HDG') name = T('HDG (magnétique corrigé)');
      else if (name === 'PASHR') name = '$PASHR' + (x.variant ? ' ' + (variants[x.variant] || x.variant) : '');
      const dev = n2kDevice(x.connection, x.address);
      const where = x.sentence === 'COG' ? x.connection
        : x.connection + (dev && dev.model ? ', ' + dev.model : '') + ', ' + numFmt(x.rate_hz, 0) + ' ' + T('Hz');
      return name + ' (' + where + ')';
    };
    return F(T('Cap : {0} — Assiette : {1} — Pilonnement : {2}'), one(n.heading, false), one(n.attitude, false),
             one(n.heave, true));
  }

  function renderLog() {
    const ul = $('log');
    ul.replaceChildren(...log.slice().reverse().map((m) =>
      el('li', { class: m.level }, el('time', null, dateFmt(m.t, false)), m.text)));
  }

  // ------------------------------------------------------------------ onglet Réglages
  function touch() { dirty = true; saveMsg = null; }

  function input(obj, key, opts) {
    const o = opts || {};
    const v = obj[key];
    const attrs = { disabled: !canCommand(), class: o.cls || (o.num ? 'n' : ''), placeholder: o.placeholder,
                    inputmode: o.num ? 'decimal' : null, value: o.num ? fieldFmt(v) : (v === undefined ? '' : v) };
    if (o.check) {
      const c = el('input', { type: 'checkbox', disabled: !canCommand() });
      c.checked = !!v;
      c.addEventListener('change', () => { obj[key] = c.checked; touch(); });
      return c;
    }
    const e = el('input', Object.assign({ type: 'text' }, attrs));
    e.addEventListener('input', () => {
      if (o.num) { const n = parseNum(e.value); if (!isNaN(n)) obj[key] = o.int ? Math.round(n) : n; }
      else obj[key] = e.value;
      touch();
    });
    return e;
  }
  function select(obj, key, choices, onChange) {
    const s = el('select', { disabled: !canCommand() }, choices.map(([v, t]) => el('option', { value: v }, t)));
    s.value = obj[key];
    s.addEventListener('change', () => { obj[key] = s.value; touch(); if (onChange) onChange(); });
    return s;
  }
  function lbl(text, ...kids) { return el('label', null, text, ...kids); }
  // Texte à trous « … {0} … {1} … » : les champs prennent la place des {n}
  function sentence(tpl, ...fields) {
    const out = [];
    tpl.split(/(\{\d+\})/).forEach((p) => {
      const m = /^\{(\d+)\}$/.exec(p);
      out.push(m ? fields[Number(m[1])] : p);
    });
    return el('label', null, out);
  }
  // SocketCAN (A-VALIDER Q43) : NMEA 2000 lu sur un bus CAN de Linux, sans format à choisir
  function isCan(c) { return c.kind === 'socketcan'; }
  // sonar au protocole Ping (T19c) : jamais renvoyé, ni variante de $PASHR
  function isPing(c) { return c.kind !== 'signalk' && (c.format === 'ping1d' || c.format === 'omniscan450'); }
  function isN2k(c) {
    return isCan(c) || (c.kind !== 'signalk' && !!c.format && c.format !== 'nmea0183' && !isPing(c));
  }
  function isSk(c) { return c.kind === 'signalk'; }
  function kindText(k) {
    return { serial: T('Série'), udp: T('UDP'), tcp: T('TCP'), signalk: T('Signal K'), socketcan: T('SocketCAN (Linux)') }[k] || k;
  }
  function connText(c) {
    if (c.kind === 'serial') return c.device + ' ' + c.baud;
    if (isCan(c)) return c.interface;
    if (c.kind === 'signalk') return c.address + ':' + c.port;
    const a = c.address ? c.address : T('toutes les interfaces');
    return c.kind === 'tcp' ? c.address + ':' + c.port : a + ' : ' + c.port;
  }

  function renderSettings() {
    const form = $('settingsForm');
    if (!model) { form.replaceChildren(); return; }
    const m = model;
    const g = el('fieldset', null, el('legend', null, T('Général')),
      lbl(T('Langue du service (console, journal du disque)'), select(m, 'language', LANGS)),
      lbl(input(m, 'record_at_start', { check: true }), T('Enregistrer dès le lancement')),
      lbl(input(m, 'simulation', { check: true }), T('Session simulée (essais avec HydroSim)')),
      m.data_dir !== undefined ? el('div', { class: 'line' }, lbl(T('Dossier des données'), input(m, 'data_dir', { cls: 'wide' }))) : null);

    // connexions
    const conns = el('fieldset', null, el('legend', null, T('Connexions')));
    m.connections.forEach((c, i) => {
      conns.append(el('div', { class: 'row' },
        el('span', { class: 'grow' }, el('b', null, c.name), ' · ', kindText(c.kind), ' · ', connText(c),
           isN2k(c) || isPing(c) ? ' · ' + formatText(c.format) : null),
        el('button', { type: 'button', disabled: !canCommand(), onclick: () => { editing = editing === i ? -1 : i; renderSettings(); } }, T('Modifier')),
        el('button', { type: 'button', class: 'danger', disabled: !canCommand(),
                       onclick: () => { m.connections.splice(i, 1); editing = -1; touch(); renderSettings(); } }, T('Supprimer'))));
      if (editing === i) conns.append(connEditor(c));
    });
    conns.append(el('button', { type: 'button', disabled: !canCommand(), onclick: () => {
      let n = 1;
      while (m.connections.some((c) => c.name === 'nmea' + n)) n++;
      m.connections.push({ name: 'nmea' + n, kind: 'udp', address: '', port: 10110, silence_s: 5, retry_s: 2 });
      editing = m.connections.length - 1;
      touch();
      renderSettings();
    } }, '+ ' + T('Ajouter une connexion')));

    // sondeurs : immersion et position du transducteur par rapport au point de position GNSS (T08, Q34 f)
    const snd = el('fieldset', null, el('legend', null, T('Sondeurs')),
      el('p', { class: 'muted' }, T('Position du transducteur par rapport au point de position GNSS (antenne ou centrale)')),
      m.connections.some(isN2k)
        ? el('p', { class: 'muted' }, T("NMEA 2000 : connexion/adresse de l'appareil, par exemple n2k/35 (adresses vues dans l'onglet État)"))
        : null,
      m.connections.some(isSk)
        ? el('p', { class: 'muted' }, T("Signal K : connexion/source, par exemple sk/n2k.c078880010efade2 (sources vues dans l'onglet État)"))
        : null);
    if (m.sounders.length) {
      const rows = m.sounders.map((s, i) => {
        if (!Array.isArray(s.offset_m)) s.offset_m = [0, 0, 0];
        if (s.latency_s === undefined) s.latency_s = 0;  // 0 par défaut (Q37 b), non écrit par le service
        return el('tr', null, el('td', null, input(s, 'key', { placeholder: 'nmea/SD, n2k/35' })),
          el('td', null, input(s, 'transducer_depth_m', { num: true })),
          el('td', null, input(s.offset_m, 0, { num: true })), el('td', null, input(s.offset_m, 1, { num: true })),
          el('td', null, input(s.offset_m, 2, { num: true })), el('td', null, input(s, 'latency_s', { num: true })),
          el('td', null, el('button', { type: 'button', class: 'danger', disabled: !canCommand(),
                                        onclick: () => { m.sounders.splice(i, 1); touch(); renderSettings(); } }, T('Supprimer'))));
      });
      snd.append(el('table', null,
        el('thead', null, el('tr', null, el('th', null, T('Connexion/émetteur')), el('th', null, T('Immersion (m)')),
          el('th', null, T('Avant (m)')), el('th', null, T('Tribord (m)')), el('th', null, T('Dessous (m)')),
          el('th', null, T('Latence (s)')), el('th', null, ''))),
        el('tbody', null, rows)));
    }
    snd.append(el('button', { type: 'button', disabled: !canCommand(), onclick: () => {
      m.sounders.push({ key: (m.connections[0] ? m.connections[0].name : 'nmea'), transducer_depth_m: 0.5, offset_m: [0, 0, 0] });
      touch();
      renderSettings();
    } }, '+ ' + T('Ajouter')));

    // écrans (T14g, A-VALIDER Q48 b 2, Q51 i, Q52) : transducteur de l'écran dont on relit les journaux .sl2 / .sl3 / .DAT / .RSD
    if (!Array.isArray(m.displays)) m.displays = [];
    const disp = el('fieldset', null, el('legend', null, T('Écrans')),
      el('p', { class: 'muted' }, T("Transducteur de l'écran dont on relit les journaux (.sl2, .sl3, .DAT, .RSD) avec « hydrobridge sonar » ; case vide : inconnu")));
    if (m.displays.length) {
      const optNum = (obj, key) => {  // nombre facultatif : vide = absent
        const e = el('input', { type: 'text', class: 'n', inputmode: 'decimal', disabled: !canCommand(),
                                value: obj[key] === undefined || obj[key] === null ? '' : fieldFmt(obj[key]) });
        e.addEventListener('input', () => {
          const n = parseNum(e.value);
          if (e.value.trim() === '' || isNaN(n)) delete obj[key]; else obj[key] = n;
          touch();
        });
        return e;
      };
      const rows = m.displays.map((d, i) => {
        // bras de levier : vue à trois cases ; toutes vides = inconnu
        const lv = Array.isArray(d.offset_m) ? { a: d.offset_m[0], t: d.offset_m[1], b: d.offset_m[2] } : {};
        const lever = (k) => {
          const e = optNum(lv, k);
          e.addEventListener('input', () => {
            if (lv.a === undefined && lv.t === undefined && lv.b === undefined) delete d.offset_m;
            else d.offset_m = [lv.a || 0, lv.t || 0, lv.b || 0];
          });
          return e;
        };
        return el('tr', null, el('td', null, input(d, 'name', { placeholder: 'HDS' })),
          el('td', null, input(d, 'sounder', { cls: 'n' })),  // vide : écran non relié à un sondeur
          el('td', null, optNum(d, 'transducer_depth_m')),
          el('td', null, lever('a')), el('td', null, lever('t')), el('td', null, lever('b')),
          el('td', null, el('button', { type: 'button', class: 'danger', disabled: !canCommand(),
                                        onclick: () => { m.displays.splice(i, 1); touch(); renderSettings(); } }, T('Supprimer'))));
      });
      disp.append(el('table', null,
        el('thead', null, el('tr', null, el('th', null, T('Nom')), el('th', null, T('Sondeur (profondeur envoyée)')),
          el('th', null, T('Immersion (m)')), el('th', null, T('Avant (m)')), el('th', null, T('Tribord (m)')),
          el('th', null, T('Dessous (m)')), el('th', null, ''))),
        el('tbody', null, rows)));
    }
    disp.append(el('button', { type: 'button', disabled: !canCommand(), onclick: () => {
      let n = 1;
      while (m.displays.some((d) => d.name === T('Écran') + ' ' + n)) n++;
      m.displays.push({ name: T('Écran') + ' ' + n });
      touch();
      renderSettings();
    } }, '+ ' + T('Ajouter un écran')));

    // cap et assiette (Q34 b, f) : automatique ou ne pas corriger
    if (!m.attitude) m.attitude = { heading: 'auto', attitude: 'auto', heave: 'auto' };
    const att = el('fieldset', null, el('legend', null, T('Cap et assiette')),
      [['heading', T('Cap')], ['attitude', T('Assiette')], ['heave', T('Pilonnement')]].map(([k, name]) =>
        el('div', null, el('span', { class: 'lead' }, name),
          [['auto', T('automatique')], ['none', T('ne pas corriger')]].map(([v, t]) => {
            const r = el('input', { type: 'radio', name: 'att_' + k, value: v, disabled: !canCommand() });
            r.checked = (m.attitude[k] || 'auto') === v;
            r.addEventListener('change', () => { if (r.checked) { m.attitude[k] = v; touch(); } });
            return lbl(r, t);
          }))));

    // renvoi
    const fw = m.forward;
    const fwd = el('fieldset', null, el('legend', null, T('Renvoi vers OpenCPN')),
      lbl(input(fw, 'enabled', { check: true }), T('Actif')),
      lbl(T('Adresse'), input(fw, 'address')), lbl(T('Port'), input(fw, 'port', { num: true, int: true })),
      el('div', null, lbl(input(fw, 'bad_checksum', { check: true }), T('Renvoyer les phrases à somme fausse')),
         lbl(input(fw, 'hbsim', { check: true }), T('Renvoyer $PHBSIM (marque de simulation)'))),
      el('h3', null, T('Par connexion')));
    for (const c of m.connections) {
      if (isSk(c)) {  // A-VALIDER Q42 e : jamais renvoyée, pas de choix
        fwd.append(el('div', { class: 'row' }, el('b', null, c.name),
          el('span', { class: 'muted' }, T('Signal K : jamais renvoyée (OpenCPN se connecte lui-même au serveur)'))));
        continue;
      }
      if (isCan(c)) {  // A-VALIDER Q43 d : jamais renvoyée, pas de choix
        fwd.append(el('div', { class: 'row' }, el('b', null, c.name),
          el('span', { class: 'muted' }, T('SocketCAN : jamais renvoyée (OpenCPN lit lui-même le bus CAN)'))));
        continue;
      }
      if (isPing(c)) {  // T19c : un sonar n'est jamais renvoyé
        fwd.append(el('div', { class: 'row' }, el('b', null, c.name),
          el('span', { class: 'muted' }, T('Sonar : jamais renvoyé'))));
        continue;
      }
      if (isN2k(c)) {  // A-VALIDER Q36 d : jamais renvoyée, pas de choix
        fwd.append(el('div', { class: 'row' }, el('b', null, c.name),
          el('span', { class: 'muted' }, T('NMEA 2000 : jamais renvoyée (OpenCPN se connecte lui-même à la passerelle)'))));
        continue;
      }
      let f = fw.filters.find((x) => x.connection === c.name);
      const view = { select: f ? f.select : 'all', types: f && f.types ? f.types.join(', ') : '' };
      const apply = () => {
        fw.filters = fw.filters.filter((x) => x.connection !== c.name);
        if (view.select !== 'all') {
          const x = { connection: c.name, select: view.select };
          if (view.select === 'types') x.types = view.types.split(/[\s,;]+/).filter((t) => t);
          fw.filters.push(x);
        }
      };
      const types = input(view, 'types', { placeholder: 'RMC, GGA, DPT', cls: 'grow' });
      types.hidden = view.select !== 'types';
      types.addEventListener('input', apply);
      fwd.append(el('div', { class: 'row' }, el('b', null, c.name),
        select(view, 'select', [['all', T('Toutes')], ['none', T('Aucune')], ['types', T('Types')]],
               () => { types.hidden = view.select !== 'types'; apply(); }), types));
    }

    // brut, direct, réseau
    const raw = el('fieldset', null, el('legend', null, T('Brut')),
      sentence(T('Nouveau fichier toutes les {0} min ou {1} Mo'), input(m.raw, 'file_minutes', { num: true }),
               input(m.raw, 'file_mb', { num: true })),
      sentence(T('Bloc écrit toutes les {0} s'), input(m.raw, 'chunk_s', { num: true })),
      sentence(T("Repère d'horloge toutes les {0} s"), input(m.raw, 'clock_s', { num: true })));
    const live = el('fieldset', null, el('legend', null, T('Direct')),
      sentence(T('Lots de sondes toutes les {0} s'), input(m.live, 'batch_s', { num: true })));
    const net = el('fieldset', null, el('legend', null, T('Réseau')),
      lbl(T('Adresse'), input(m.network, 'address', { placeholder: T('toutes les interfaces') })),
      lbl(T('Port'), input(m.network, 'port', { num: true, int: true })),
      el('span', { class: 'muted' }, '(' + T('appliqué au prochain lancement') + ')'));

    const msg = saveMsg ? (saveMsg.ok ? el('p', { class: 'okmsg' }, saveMsg.text)
      : el('div', { class: 'errors' }, el('p', null, saveMsg.text), el('ul', null, (saveMsg.errors || []).map((e) => el('li', null, e)))))
      : null;
    const actions = el('div', { class: 'actions' },
      el('button', { type: 'button', disabled: !canCommand(), onclick: () => {
        dirty = false; saveMsg = null; editing = -1; model = JSON.parse(JSON.stringify(config)); renderSettings();
      } }, T('Annuler les changements')),
      el('button', { type: 'button', class: 'primary', disabled: !canCommand(), onclick: save }, T('Enregistrer les réglages')));
    form.replaceChildren(...[g, conns, snd, disp, att, fwd, raw, live, net, msg, actions].filter((x) => x));
  }

  // Sources vues sur la connexion (onglet État) avec une case « Ignorer » chacune (A-VALIDER Q42 c bis 3) : une
  // source ignorée reste dans le brut, la recette ne la lit pas. Sources ignorées non vues : gardées dans la liste.
  function sourcesEditor(c) {
    const x = st ? st.sources.find((s) => s.name === c.name) : null;
    const seen = [];  // [nom, description]
    if (x && x.signalk) for (const s of x.signalk.sources) seen.push([s.source, s.origin || '']);
    else if (x && x.n2k) for (const d of x.n2k.devices)
      seen.push([String(d.address), (d.model || T('modèle inconnu')) + ' · PGN ' + d.pgns.map((p) => p.pgn).join(', ')]);
    else if (x && x.emitters) for (const e of x.emitters) seen.push([e.emitter, e.sentences.map((p) => p.sentence).join(', ')]);
    const ign = Array.isArray(c.ignore) ? c.ignore : [];
    for (const n of ign) if (!seen.some((s) => s[0] === n)) seen.push([n, T('non vue')]);
    const box = el('div', { class: 'line' }, el('h3', null, T('Sources vues')));
    if (!seen.length) {
      box.append(el('p', { class: 'muted' }, T("Aucune source vue (connexion à enregistrer et à démarrer d'abord)")));
      return box;
    }
    box.append(el('p', { class: 'muted' }, T("Source ignorée : gardée dans le brut, ni sondes ni position ni cap tirés d'elle")));
    for (const [name, desc] of seen) {
      const cb = el('input', { type: 'checkbox', disabled: !canCommand() });
      cb.checked = ign.includes(name);
      cb.addEventListener('change', () => {
        const l = (Array.isArray(c.ignore) ? c.ignore : []).filter((n) => n !== name);
        if (cb.checked) l.push(name);
        if (l.length) c.ignore = l; else delete c.ignore;
        touch();
      });
      box.append(el('div', null, lbl(cb, T('Ignorer')), ' ', el('b', null, name), desc ? ' · ' + desc : null));
    }
    return box;
  }

  // Jeton d'accès d'un serveur Signal K protégé (A-VALIDER Q45 c) : la page ne voit jamais le jeton, seulement
  // « token_set » ; la demande part de la connexion enregistrée (même nom, hôte et port)
  let skMsg = null;  // { conn, ok, text } : réponse à la dernière demande envoyée
  function skAccessBlock(c) {
    const box = el('div', { class: 'sub' }, el('b', null, T("Jeton d'accès")), ' · ',
      c.token_set ? T('présent (dans hydrobridge.json, champ token)') : T('aucun : lecture anonyme'));
    const saved = config ? (config.connections || []).find((x) => x.name === c.name && x.kind === 'signalk' &&
      x.address === c.address && Number(x.port) === Number(c.port)) : null;
    const a = st && Array.isArray(st.signalk_access) ? st.signalk_access.find((x) => x.connection === c.name) : null;
    const states = {
      pending: ['warn', T("En attente : approuvez la demande « HydroBridge » dans l'administration du serveur (Security → Access Requests)")],
      granted: ['okmsg', T('Accès accordé : jeton enregistré')],
      denied: ['errors', T("Accès refusé par l'administrateur du serveur")],
      failed: ['errors', a && a.detail ? a.detail : ''],
    };
    if (!saved) {
      box.append(el('p', { class: 'muted' }, T("Enregistrez les réglages avant de demander l'accès")));
      return box;
    }
    const pending = a && a.state === 'pending';
    box.append(' ', el('button', { type: 'button', disabled: !canCommand() || pending, onclick: () => {
      call('signalk_access', { connection: c.name }).then((r) => {
        skMsg = r.type === 'signalk_access_ok' ? null : { conn: c.name, ok: false, text: r.message || '' };
        renderSettings();
      });
    } }, T("Demander l'accès")));
    if (a && states[a.state]) box.append(el('p', { class: states[a.state][0] }, states[a.state][1]));
    if (skMsg && skMsg.conn === c.name) box.append(el('p', { class: 'errors' }, skMsg.text));
    return box;
  }

  function connEditor(c) {
    const box = el('div', { class: 'sub' });
    const draw = () => {
      const wasSk = isSk(c);
      const wasCan = isCan(c);
      // SocketCAN proposé sous Linux seulement (A-VALIDER Q43 c), ou si le fichier en a déjà une
      const kinds = [['serial', T('Série')], ['udp', T('UDP')], ['tcp', T('TCP')], ['signalk', T('Signal K')]];
      if ((st && st.socketcan) || wasCan) kinds.push(['socketcan', T('SocketCAN (Linux)')]);
      const kind = select(c, 'kind', kinds, () => {
        delete c.interface;
        if (wasCan) delete c.format;
        if (c.kind === 'serial') { delete c.address; delete c.port; c.device = c.device || ''; c.baud = c.baud || 4800; }
        else if (c.kind === 'signalk') {  // A-VALIDER Q42 a : format imposé, port 3000, jamais renvoyée
          delete c.device; delete c.baud; delete c.format; delete c.pashr;
          c.address = c.address || 'localhost'; c.port = 3000;
          model.forward.filters = model.forward.filters.filter((x) => x.connection !== c.name);
        } else if (c.kind === 'socketcan') {  // A-VALIDER Q43 c : interface seulement, jamais renvoyée
          delete c.device; delete c.baud; delete c.address; delete c.port; delete c.format; delete c.pashr;
          c.interface = 'can0';
          model.forward.filters = model.forward.filters.filter((x) => x.connection !== c.name);
        } else {
          delete c.device; delete c.baud; c.address = c.address || '';
          c.port = wasSk || wasCan || !c.port ? 10110 : c.port;
        }
        renderSettings();  // renvoi et sondeurs dépendent du type
      });
      // format (A-VALIDER Q36 b) : choisir une passerelle propose son transport habituel
      const fv = { format: c.format || 'nmea0183' };
      const format = select(fv, 'format', ['nmea0183', 'yd_raw', 'actisense_n2k_ascii', 'actisense_ngt1', 'ping1d',
                                           'omniscan450'].map(
        (f) => [f, formatText(f)]), () => {
        if (fv.format === 'nmea0183') delete c.format;
        else c.format = fv.format;
        if (isN2k(c) || isPing(c)) {
          delete c.pashr;
          // pas de choix de phrases à renvoyer pour une connexion NMEA 2000
          model.forward.filters = model.forward.filters.filter((x) => x.connection !== c.name);
        }
        // sonars au protocole Ping (T19c) : ports du set de HydroSim (hypothèses, A-VALIDER Q59)
        const proposed = { yd_raw: ['udp', 1457], actisense_n2k_ascii: ['tcp', 60002], actisense_ngt1: ['serial', 115200],
                           ping1d: ['udp', 9090], omniscan450: ['tcp', 51200] };
        const p = proposed[fv.format];
        if (p && p[0] === 'serial') {
          c.kind = 'serial'; delete c.address; delete c.port; c.device = c.device || ''; c.baud = p[1];
        } else if (p) {
          c.kind = p[0]; delete c.device; delete c.baud; c.address = c.address || ''; c.port = p[1];
        }
        renderSettings();  // renvoi et sondeurs dépendent du format
      });
      const parts = [lbl(T('Nom'), input(c, 'name')), isSk(c) || isCan(c) ? null : lbl(T('Format'), format),
                     lbl(T('Type'), kind)];
      if (isCan(c)) {
        parts.push(lbl(T('Interface'), input(c, 'interface', { placeholder: 'can0' })));
      } else if (isSk(c)) {
        parts.push(lbl(T('Hôte du serveur'), input(c, 'address', { placeholder: 'localhost, 192.168.1.10' })),
                   lbl(T('Port'), input(c, 'port', { num: true, int: true })));
      } else if (c.kind === 'serial') {
        parts.push(lbl(T('Port série'), input(c, 'device', { placeholder: 'COM3, /dev/ttyUSB0' })),
                   lbl(T('Débit'), select(c, 'baud', [4800, 9600, 19200, 38400, 57600, 115200].map((b) => [b, String(b)]),
                                          () => { c.baud = Number(c.baud); })));
      } else {
        parts.push(lbl(c.kind === 'tcp' ? T('Hôte') : T('Adresse'),
                       input(c, 'address', { placeholder: c.kind === 'tcp' ? '192.168.4.1' : T('toutes les interfaces') })),
                   lbl(T('Port'), input(c, 'port', { num: true, int: true })));
      }
      const pv = { pashr: c.pashr || '' };
      if (c.latency_s === undefined) c.latency_s = 0;  // 0 par défaut (Q37 c), non écrit par le service
      parts.push(lbl(T('Délai de silence (s)'), input(c, 'silence_s', { num: true })),
                 lbl(T('Nouvel essai (s)'), input(c, 'retry_s', { num: true })),
                 lbl(T('Latence (s)'), input(c, 'latency_s', { num: true })));
      if (!isN2k(c) && !isSk(c) && !isPing(c))  // variante de $PASHR : NMEA 0183 seulement (Q36 b)
        parts.push(lbl(T('Variante de $PASHR'), select(pv, 'pashr', [['', T('— non réglée —')],
          ['novatel', T('NovAtel / Trimble (pilonnement vers le haut)')],
          ['sbg', T('SBG Ellipse (pilonnement vers le bas)')],
          ['sbg_wassp', T('SBG, sortie WASSP (pilonnement vers le haut)')]],
          () => { if (pv.pashr) c.pashr = pv.pashr; else delete c.pashr; })));
      if (isSk(c)) parts.push(skAccessBlock(c));
      parts.push(sourcesEditor(c));
      parts.push(el('button', { type: 'button', onclick: () => { editing = -1; renderSettings(); } }, T('Valider')));
      box.replaceChildren(...parts.filter((x) => x));
    };
    draw();
    return box;
  }

  function save() {
    if (st && st.recording &&
        !confirm(T('Un enregistrement est en cours : ces réglages ferment la session et en ouvrent une nouvelle (coupure de 1 à 2 s). Continuer ?')))
      return;
    call('set_config', { config: model }).then((r) => {
      if (r.type === 'config_ok') {
        dirty = false;
        editing = -1;
        saveMsg = { ok: true, text: T('Réglages enregistrés') };
        call('get_config').then((c) => { onConfig(c); renderSettings(); });
      } else {
        saveMsg = { ok: false, text: r.message || '', errors: r.errors };
        renderSettings();
      }
    });
  }

  // ------------------------------------------------------------------ onglet Exports (T19h, A-VALIDER Q71)
  // Fichiers préparés par le service (GET export?…) et enregistrés par le navigateur ; lecture libre, sauf le CSB et ses
  // réglages (appareils appairés : commande csb_export, puis téléchargement par ticket). Rien n'est envoyé ailleurs.
  const exp = { sessions: [], session: '', items: [], simulated: false, loaded: false, from: '', to: '', rejected: false,
                msg: null, busy: false };
  const csb = { model: null, missing: [], dirty: false, accept: false, form: 'geojson', msg: null };

  function exportsOpen() {
    if (!connected) { exportsRender(); csbRender(); return; }
    call('export_list', { session: exp.session }).then((r) => {
      if (r.type !== 'export_list') { exp.msg = { ok: false, text: r.message || '' }; exportsRender(); return; }
      exp.loaded = true;
      exp.sessions = r.sessions;
      exp.session = r.session;
      exp.items = r.items;
      exp.simulated = r.simulated;
      exportsRender();
      csbRender();
    });
    csbLoad();
  }
  // Champ « AAAA-MM-JJTHH:MM[:SS] » lu en UTC → µs ; vide : null ; fin : dernière µs de la seconde ou de la minute donnée
  function utcField(v, end) {
    if (!v) return null;
    const t = Date.parse(v + 'Z') * 1000;
    return end ? t + (v.length > 16 ? 1e6 : 60e6) - 1 : t;
  }
  function exportRange() {
    const a = utcField(exp.from, false), b = utcField(exp.to, true);
    if (Number.isNaN(a) || Number.isNaN(b) || (a !== null && b !== null && a > b)) return null;
    return { a, b };
  }
  function productName(p) {
    return { soundings: T('Sondes (CSV)'), mosaic: T('Mosaïques (GeoTIFF)'), contacts_gpx: T('Contacts (GPX)'),
             contacts_geojson: T('Contacts (GeoJSON)'), classes_tif: T('Nature du fond (GeoTIFF)'),
             classes_csv: T('Nature du fond, légende (CSV)'), recipes: T('Recettes (JSON)') }[p] || p;
  }
  // Télécharge un fichier du service ; erreur : texte de la réponse
  async function download(url, fallback) {
    const r = await fetch(url);
    if (!r.ok) throw new Error(await r.text());
    const m = /filename\*=UTF-8''([^;]+)/.exec(r.headers.get('Content-Disposition') || '');
    const href = URL.createObjectURL(await r.blob());
    const a = el('a', { href, download: m ? decodeURIComponent(m[1]) : fallback });
    document.body.append(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(href), 60000);
    return { name: a.getAttribute('download'), count: (r.headers.get('X-Export-Count') || '').split(' ').map(Number) };
  }
  function exportsDownload(it) {
    const g = exportRange();
    if (!g) { exp.msg = { ok: false, text: T('intervalle invalide') }; exportsRender(); return; }
    const q = new URLSearchParams({ session: exp.session, product: it.product, log: it.log, lang });
    if (g.a !== null) q.set('from', String(g.a));
    if (g.b !== null) q.set('to', String(g.b));
    if (exp.rejected) q.set('rejected', '1');
    exp.busy = true;
    exp.msg = null;
    exportsRender();
    download('export?' + q.toString(), it.product).then((d) => {
      let text = F(T('Fichier téléchargé : {0}'), d.name);
      if (it.product === 'soundings') {
        text += ' · ' + F(T('{0} sondes'), numFmt(d.count[0], 0));
        if (d.count[1]) text += ' · ' + F(T('{0} rejetées laissées de côté'), numFmt(d.count[1], 0));
      }
      exp.msg = { ok: true, text };
    }).catch((e) => { exp.msg = { ok: false, text: e.message || T('téléchargement impossible') }; })
      .finally(() => { exp.busy = false; exportsRender(); });
  }
  function exportsRender() {
    const card = $('exportsCard');
    if (card.contains(document.activeElement) && document.activeElement.type === 'datetime-local') return;  // saisie en cours
    const parts = [el('h2', null, T('Exports'))];
    if (!exp.loaded || !exp.sessions.length) {
      parts.push(el('p', { class: 'muted' }, exp.loaded ? T('Aucune session dans le dossier des données.') : T('Lecture…')));
      if (exp.msg) parts.push(el('p', { class: 'errors' }, exp.msg.text));
      card.replaceChildren(...parts);
      return;
    }
    const sel = el('select', null, exp.sessions.map((s) => el('option', { value: s }, s)));
    sel.value = exp.session;
    sel.addEventListener('change', () => { exp.session = sel.value; exp.msg = null; csb.msg = null; exportsOpen(); });
    const time = (key) => {
      const i = el('input', { type: 'datetime-local', step: '1', value: exp[key] });
      i.addEventListener('change', () => { exp[key] = i.value; });
      return i;
    };
    const rej = el('input', { type: 'checkbox' });
    rej.checked = exp.rejected;
    rej.addEventListener('change', () => { exp.rejected = rej.checked; });
    parts.push(el('div', null, lbl(T('Session'), sel), exp.simulated ? el('b', { class: 'warn' }, T('SIMULATION')) : null));
    parts.push(el('div', null, sentence(T('du {0} au {1} (UTC)'), time('from'), time('to')),
      el('span', { class: 'muted' }, T('vide : toute la session'))));
    parts.push(el('p', { class: 'muted help' }, T("L'intervalle vaut pour les sondes, les contacts et le CSB ; mosaïques et recettes sont toujours entières.")));
    parts.push(el('div', null, lbl(rej, T('Avec les sondes rejetées'))));
    for (const it of exp.items) {
      if (it.product === 'csb') continue;
      parts.push(el('div', { class: it.available ? 'row' : 'row off' },
        el('span', { class: 'grow' }, el('b', null, productName(it.product)), it.log ? ' · ' + it.log : null,
          it.available ? null : el('span', { class: 'why' }, it.reason)),
        el('button', { type: 'button', disabled: !it.available || exp.busy || !connected, onclick: () => exportsDownload(it) },
          T('Télécharger'))));
    }
    if (exp.msg) parts.push(el('p', { class: exp.msg.ok ? 'okmsg' : 'errors', role: 'status' }, exp.msg.text));
    card.replaceChildren(...parts);
  }

  function csbLoad() {
    if (!canCommand()) { csb.model = null; csbRender(); return; }
    call('csb_settings').then((r) => {
      if (r.type !== 'csb_settings') return;
      csb.missing = r.missing;
      if (!csb.dirty) csb.model = r.csb;
      csbRender();
    });
  }
  function csbSave() {
    csb.model.vessel_length_m = Math.round(Number(csb.model.vessel_length_m) || 0);
    call('csb_save', { csb: csb.model }).then((r) => {
      if (r.type === 'csb_save') {
        csb.model = r.csb;
        csb.missing = r.missing;
        csb.dirty = false;
        csb.msg = { ok: true, text: T('Réglages enregistrés') };
      } else {
        csb.msg = { ok: false, text: (r.errors || [r.message || '']).join(' · ') };
      }
      csbRender();
    });
  }
  function csbExport() {
    const g = exportRange();
    if (!g) { csb.msg = { ok: false, text: T('intervalle invalide') }; csbRender(); return; }
    exp.busy = true;
    csb.msg = null;
    csbRender();
    call('csb_export', { session: exp.session, from_us: g.a, to_us: g.b, form: csb.form, accept_cc0: csb.accept }).then(async (r) => {
      if (r.type !== 'csb_export') throw new Error(r.message || '');
      for (const f of r.files) await download(f.url + '&lang=' + lang, f.name);
      csb.msg = { ok: true, text: F(T('Fichier téléchargé : {0}'), r.files.map((f) => f.name).join(', ')) + ' · ' +
        F(T("{0} sondes valides ; écartées : {1} rejetées, {2} douteuses, {3} interpolées, {4} à l'estime"),
          ...[r.written, r.rejected, r.doubtful, r.interpolated, r.dead_reckoning].map((n) => numFmt(n, 0))) };
      csb.accept = false;  // à cocher à chaque export
    }).catch((e) => { csb.msg = { ok: false, text: e.message || T('téléchargement impossible') }; })
      .finally(() => { exp.busy = false; csbRender(); exportsRender(); });
  }
  function csbRender() {
    const card = $('csbCard');
    card.hidden = !exp.loaded || !exp.sessions.length;
    if (card.hidden || (card.contains(document.activeElement) && document.activeElement.type === 'text' && csb.dirty)) return;
    const parts = [el('h2', null, T("CSB de l'OHI"))];
    if (!canCommand() || !csb.model) {
      parts.push(el('p', { class: 'muted' }, T('Réservé aux appareils appairés.')));
      card.replaceChildren(...parts);
      return;
    }
    const field = (key, text) => {
      const i = el('input', { type: 'text', value: key === 'vessel_length_m' && !csb.model[key] ? '' : csb.model[key],
                              inputmode: key === 'vessel_length_m' ? 'numeric' : key === 'email' ? 'email' : null });
      i.addEventListener('input', () => { csb.model[key] = i.value; csb.dirty = true; csb.msg = null; });
      return el('label', null, el('span', null, text), i);
    };
    parts.push(el('div', { class: 'fields' }, field('organization', T('Organisme (Trusted Node)')),
      field('email', T('Adresse électronique de contact')), field('prefix', T('Préfixe donné par le DCDB'))));
    parts.push(el('h3', null, T('Facultatif')));
    parts.push(el('div', { class: 'fields' }, field('vessel_type', T('Type du bateau')),
      field('vessel_length_m', T('Longueur du bateau (m)')), field('sounder_make', T('Marque du sondeur')),
      field('sounder_model', T('Modèle du sondeur')), field('vessel_name', T('Nom du bateau')),
      field('vessel_id', T('MMSI ou IMO'))));
    parts.push(el('p', { class: 'muted help' }, T('Le nom et le MMSI identifient votre bateau publiquement')));
    parts.push(el('div', { class: 'actions' }, el('button', { type: 'button', onclick: csbSave }, T('Enregistrer'))));
    if (csb.missing.length && !exp.simulated)
      parts.push(el('p', { class: 'warn' }, F(T('À remplir et enregistrer avant le premier export : {0}'), csb.missing.join(', '))));
    const it = exp.items.find((x) => x.product === 'csb');
    const form = el('select', null, [['geojson', 'GeoJSON CSB 3.1'], ['csv', T('CSV + métadonnées JSON')]]
      .map(([v, t]) => el('option', { value: v }, t)));
    form.value = csb.form;
    form.addEventListener('change', () => { csb.form = form.value; });
    const ok = el('input', { type: 'checkbox' });
    ok.checked = csb.accept;
    const btn = el('button', { type: 'button', class: 'primary', onclick: csbExport }, T('Télécharger'));
    const enable = () => {
      btn.disabled = !csb.accept || !it || !it.available || exp.busy || (csb.missing.length > 0 && !exp.simulated);
    };
    ok.addEventListener('change', () => { csb.accept = ok.checked; enable(); });
    enable();
    parts.push(el('div', null, lbl(T('Forme'), form)));
    parts.push(el('p', { class: 'muted help' }, T("Sondes valides seulement, sur l'intervalle choisi plus haut. Les sondes rejetées dans BathyView y figurent quand même.")));
    parts.push(el('label', { class: 'accept' }, ok, T("J'accepte que ces données soient versées au domaine public (CC0 1.0) si je les transmets")));
    parts.push(el('p', { class: 'muted help' }, T("HydroBridge n'envoie rien : vous transmettez vous-même le fichier. Il montre où et quand le bateau a navigué ; un intervalle de temps permet d'écarter le port. Certains États limitent la collecte de sondes dans leurs eaux.")));
    if (it && !it.available) parts.push(el('p', { class: 'muted' }, it.reason));
    parts.push(el('div', { class: 'actions' }, btn));
    if (csb.msg) parts.push(el('p', { class: csb.msg.ok ? 'okmsg' : 'errors', role: 'status' }, csb.msg.text));
    card.replaceChildren(...parts);
  }

  // ------------------------------------------------------------------ onglet Échogramme (T14g, A-VALIDER Q46 b 1, Q52)
  // Journaux d'écran relus par « hydrobridge sonar » (recette « sonar » de la session) ; images rendues par le
  // service (GET echogram.png, palette grise, ambre ou nuit) ; temps de gauche à droite ; voies d'un journal :
  // primaire, secondaire, DownScan, latéral (bâbord au-dessus, tribord au-dessous). Barre de temps (glisser), molette
  // ou pincement pour zoomer le temps, flèches pour avancer d'un écran, clic = curseur.
  // Plusieurs journaux à la fois (T19j, A-VALIDER Q62 c, Q65) : journaux et sonars en direct cochés dans la liste
  // « Journaux », une case par voie ; bandes (journal × voie) empilées sur un même axe du temps (heure GNSS ; journal
  // daté non recalé : heure du journal ; journal sans date : seul) ; un zoom du temps, un curseur ; bandes cachées,
  // déplacées (▲ ▼, prise ⠿), hauteur réglée (poignée) ; profondeur de chaque bande : échelle automatique sur la vue
  // (rendue par le service, en-tête X-Echo-Range) ou zoom (Maj + molette, Maj + glisser, deux doigts ; double-clic :
  // échelle automatique) ; disposition gardée par le navigateur (localStorage, echoview.js). Calculs dans echoview.js.
  const ECHO_PAL_KEY = 'hydrobridge.echo.palette';
  const ECHO_LAYOUT_KEY = 'hydrobridge.echo.layout';
  const EV = window.HbEcho;
  // Curseur partagé avec la carte de BathyView (T16, A-VALIDER Q53) : un curseur demandé depuis la carte (origin
  // « map ») est suivi (journal coché, vue centrée sur le ping) si l'onglet est ouvert, sinon gardé pour sa prochaine
  // ouverture ; les curseurs posés dans d'autres pages sont ignorés.
  // Sonars ouverts en direct (T19d, A-VALIDER Q60) : journaux « live:<connexion> » de l'enregistrement en cours, en
  // tête de la liste ; voies relues chaque seconde ; vue des 60 dernières secondes qui suit le dernier ping tant que son
  // bord droit est au bout (glisser vers le passé arrête le suivi, revenir au bout le reprend).
  const ECHO_LIVE_IDS = 'live:';  // journaux en direct cochés : rangés à part (toutes sessions)
  const echo = { sessions: [], session: '', entries: [], loaded: false, msg: '', infos: new Map(), errs: new Map(),
                 checked: [], view: null, pal: load(ECHO_PAL_KEY) === 'gray' ? 'gray' : 'amber', lines: true,
                 cursor: null, bands: [], timer: null, built: false, opened: false, mapCursor: null, follow: null,
                 liveTimer: null, liveBusy: false, layout: EV.parseLayout(load(ECHO_LAYOUT_KEY)), saveTimer: null,
                 alignEls: new Map(), timeBar: null, contacts: [], showContacts: true, selected: '', dlg: null,
                 targets: [], searched: false, search: null, searchMsg: '',
                 searchMode: load(SEARCH_KEY) === 'sensitive' ? 'sensitive' : 'careful' };

  function echoSave(now) {
    clearTimeout(echo.saveTimer);
    const w = () => store(ECHO_LAYOUT_KEY, EV.serializeLayout(echo.layout));
    if (now) w(); else echo.saveTimer = setTimeout(w, 300);
  }
  function echoChanName(c) {
    return { 0: T('Primaire'), 1: T('Secondaire'), 2: T('DownScan'), 3: T('Latéral bâbord'), 4: T('Latéral tribord'),
             5: T('Latéral (bâbord en haut, tribord en bas)') }[c] || F(T('Voie {0}'), c);
  }
  function echoMethod(a) {
    if (!a) return '';
    const m = { depth: F(T('profondeurs du sondeur {0}'), a.source || '?'), track: T('route (positions du journal)'),
                log_time: T('heure du journal'), forced: T('décalage imposé (--decalage)'),
                live: T('en direct (heure GNSS de HydroBridge)') }[a.method];
    return m ? m : T('aucun, navigation du journal');
  }
  // heure UTC (hh:mm:ss, ou hh:mm:ss,mmm)
  function utcFmt(us, ms) {
    const d = new Date(Math.round(us / 1000));
    const p = (n, k) => String(n).padStart(k || 2, '0');
    let s = p(d.getUTCHours()) + ':' + p(d.getUTCMinutes()) + ':' + p(d.getUTCSeconds());
    if (ms) s += (lang === 'en' ? '.' : ',') + p(d.getUTCMilliseconds(), 3);
    return s;
  }
  // journaux cochés lus (dans l'ordre de la liste)
  function echoShown() {
    return echo.checked.map((id) => echo.infos.get(id)).filter((i) => i);
  }
  // heure de l'axe commun
  function echoTimeText(t, ms) {
    const shown = echoShown();
    const k = shown.length ? EV.axisOf(shown) : 'gnss';
    if (k === 'gnss') return utcFmt(t, ms) + ' UTC';
    if (k === 'log') return utcFmt(t, ms) + ' ' + T('(heure du journal)');
    const ext = EV.extent(shown);
    return durFmt(t - (ext ? ext.t0 : 0));
  }
  function echoEntry(id) { return echo.entries.find((e) => e.id === id); }
  function echoKind(id) {
    const i = echo.infos.get(id);
    if (i) return EV.axisKind(i);
    const e = echoEntry(id);
    return e ? EV.entryKind(e) : 'gnss';
  }
  // journaux cochés gardés : ceux de la session, et les sonars en direct
  function echoKeepChecked() {
    const L = echo.layout;
    L.checked[echo.session] = echo.checked.filter((id) => !id.startsWith(ECHO_LIVE_IDS));
    L.checked[ECHO_LIVE_IDS] = echo.checked.filter((id) => id.startsWith(ECHO_LIVE_IDS));
    echoSave(true);
  }

  function echoOpen() {
    echo.opened = true;
    if (!connected) { echoRender(); return; }
    if (echo.mapCursor) {  // curseur venu de la carte : sa session et son journal
      echo.follow = echo.mapCursor;
      echo.mapCursor = null;
      if (echo.follow.session !== echo.session && !String(echo.follow.log).startsWith(ECHO_LIVE_IDS)) {
        echo.session = echo.follow.session;  // autre session : ses journaux cochés gardés, plus celui du curseur
        echo.loaded = false;
        echo.checked = [];
        echo.infos.clear();
      }
    }
    call('sonar_logs', { session: echo.session }).then((r) => {
      if (r.type !== 'sonar_logs') { echo.msg = r.message || ''; echoRender(); return; }
      const sessionChanged = (r.session || '') !== echo.session || !echo.loaded;
      setTimeout(contactsLoad, 0);  // une fois la session choisie
      echo.loaded = true;
      echo.sessions = r.sessions || [];
      echo.session = r.session || '';
      echo.entries = (r.live || []).concat(r.logs || []);
      echo.msg = '';
      const found = (id) => echo.entries.some((e) => e.id === id && e.found);
      if (echo.follow && !found(echo.follow.log)) echo.follow = null;
      // journaux cochés : ceux gardés pour cette session (et les sonars en direct), sinon le premier trouvé
      let want = echo.checked;
      if (sessionChanged) {
        const L = echo.layout;
        const kept = L.checked[echo.session], keptLive = L.checked[ECHO_LIVE_IDS];
        want = kept || keptLive ? (keptLive || []).concat(kept || []) : [];
        if (!kept && !keptLive) { const first = echo.entries.find((e) => e.found); if (first) want = [first.id]; }
      }
      if (echo.follow && !want.includes(echo.follow.log)) want = want.concat([echo.follow.log]);
      echoSetChecked(want, echo.follow ? echo.follow.log : null);
      for (const id of [...echo.infos.keys()]) if (!echo.checked.includes(id)) echo.infos.delete(id);
      echo.built = false;
      echoRender();
      echoLoad(echo.checked, true);
    });
  }
  // Journaux cochés : trouvés, dans l'ordre de la liste ; un journal sans date seul (Q65 d), `prefer` gardé d'abord
  function echoSetChecked(ids, prefer) {
    const order = echo.entries.filter((e) => e.found && ids.includes(e.id)).map((e) => e.id);
    if (prefer && order.includes(prefer)) { order.splice(order.indexOf(prefer), 1); order.unshift(prefer); }
    const out = [];
    for (const id of order) if (EV.canAdd(out.map(echoKind), echoKind(id))) out.push(id);
    echo.checked = echo.entries.filter((e) => out.includes(e.id)).map((e) => e.id);
  }
  // Voies des journaux `ids` lues (sonar_log) ; `all` : relues même si déjà lues
  function echoLoad(ids, all) {
    const todo = ids.filter((id) => all || !echo.infos.has(id));
    if (!todo.length) { echoAfterLoad(); return; }
    Promise.all(todo.map((id) => call('sonar_log', { session: echo.session, log: id }).then((r) => {
      if (r.type !== 'sonar_log') { echo.infos.delete(id); echo.errs.set(id, r.message || ''); return; }
      echo.errs.delete(id);
      echo.infos.set(id, r);
    }))).then(() => {
      // un journal relu peut se révéler sans date : la règle « seul » est refaite
      echoSetChecked(echo.checked, echo.follow ? echo.follow.log : null);
      echoAfterLoad();
    });
  }
  function echoAfterLoad() {
    const shown = echoShown();
    const ext = EV.extent(shown);
    if (ext && (!echo.view || !EV.overlaps(echo.view, ext)))
      echo.view = EV.initialView(ext, shown.some((i) => i.live));
    if (!ext) echo.view = null;
    clearInterval(echo.liveTimer);
    echo.liveTimer = echo.checked.some((id) => id.startsWith(ECHO_LIVE_IDS)) ? setInterval(echoLiveTick, 1000) : null;
    echo.built = false;
    echoRender();
    if (echo.follow && echo.infos.has(echo.follow.log)) { const f = echo.follow; echo.follow = null; echoApply(f); }
    else if (echo.follow && echo.follow.pass) { const e = echo.errs.get(echo.follow.log); echo.follow = null; if (e) alert(e); }
  }
  function echoToggle(id, on) {
    const ids = echo.checked.filter((x) => x !== id);
    if (on) ids.push(id);
    echoSetChecked(ids, null);
    echoKeepChecked();
    for (const x of [...echo.infos.keys()]) if (!echo.checked.includes(x)) echo.infos.delete(x);
    if (!on && echo.cursor && echo.cursor.log === id) echo.cursor = null;
    echoLoad(echo.checked, false);
  }

  // Sonars en direct : voies relues ; vue décalée jusqu'au dernier ping si son bord droit était au bout
  function echoLiveTick() {
    if (tab !== 'echogram' || !connected || echo.liveBusy || echo.dlg) return;
    const ids = echo.checked.filter((id) => id.startsWith(ECHO_LIVE_IDS));
    if (!ids.length) return;
    echo.liveBusy = true;
    const before = EV.extent(echoShown());
    const wasEnd = !!(echo.view && before && EV.atEnd(echo.view, before));
    const key = (i) => i ? i.channels.map((c) => c.channel + ':' + c.top_m + ':' + c.bottom_m).join(',') : '';
    let rebuild = false;
    Promise.all(ids.map((id) => call('sonar_log', { session: echo.session, log: id }).then((r) => {
      const old = echo.infos.get(id);
      if (r.type !== 'sonar_log') {  // enregistrement arrêté : plus de pings en mémoire
        if (old) rebuild = true;
        echo.infos.delete(id);
        echo.errs.set(id, r.message || '');
        return;
      }
      if (key(old) !== key(r)) rebuild = true;
      echo.errs.delete(id);
      echo.infos.set(id, r);
    }))).then(() => {
      echo.liveBusy = false;
      const ext = EV.extent(echoShown());
      if (ext && (!echo.view || wasEnd || !EV.overlaps(echo.view, ext)))
        echo.view = echo.view && wasEnd ? EV.follow(echo.view, ext) : EV.initialView(ext, true);
      if (rebuild) { echo.built = false; echoRender(); }
      else { echoInfoText(); echoDraw(false); }
    });
  }

  // Curseur poussé par HydroBridge (message « cursor ») : seuls ceux de la carte sont suivis
  function echoShared(m) {
    if (m.clear) { echo.mapCursor = null; return; }
    if (m.origin !== 'map') return;
    echo.mapCursor = m;
    if (tab !== 'echogram') return;  // appliqué à la prochaine ouverture de l'onglet
    const live = String(m.log).startsWith(ECHO_LIVE_IDS);
    if ((live || echo.session === m.session) && echo.infos.has(m.log) && echo.built) {
      echo.mapCursor = null;
      echoApply(m);
    } else if ((live || echo.session === m.session) && echo.loaded) {  // journal coché (Q65 g), puis curseur
      echo.follow = m;
      echo.mapCursor = null;
      echoSetChecked(echo.checked.concat([m.log]), m.log);
      echoKeepChecked();
      for (const x of [...echo.infos.keys()]) if (!echo.checked.includes(x)) echo.infos.delete(x);
      echoLoad(echo.checked, false);
    } else {
      echoOpen();
    }
  }
  // Vue centrée sur le ping du curseur (largeur gardée), curseur posé
  function echoApply(m) {
    const info = echo.infos.get(m.log);
    if (!info) return;
    const t = EV.toAxis(info, m.t_log_us);
    const span = echo.view ? echo.view.t1 - echo.view.t0 : EV.LIVE_SPAN;
    echo.view = { t0: t - span / 2, t1: t + span / 2 };
    if (m.pass) { echoDraw(false); passOpen(m.pass); return; }  // contact demandé depuis la carte
    if (m.contact) { echo.selected = m.contact; echoDraw(false); return; }  // « Voir » de la liste des contacts
    echo.cursor = { t, log: m.log, chan: m.chan, info: m };
    echoDraw(false);
    echoCursorText();
  }

  // bandes montrées (journal × voie), dans l'ordre gardé
  function echoBandList() {
    const all = [];
    for (const id of echo.checked) {
      const info = echo.infos.get(id);
      if (!info) continue;
      for (const ch of EV.sortChannels(info.channels)) {
        const key = EV.bandKey(echo.session, id, ch.channel);
        if (!echo.layout.hidden.includes(key)) all.push({ key, id, info, ch });
      }
    }
    const order = EV.orderBands(all.map((b) => b.key), echo.layout.order);
    return order.map((k) => all.find((b) => b.key === k));
  }
  function echoBandLabel(b) {
    const parts = [b.info.file, echoChanName(b.ch.chan)];
    if (b.ch.f_khz) parts.push(numFmt(b.ch.f_khz) + ' ' + T('kHz'));
    if (b.info.simulated) parts.push(T('SIMULATION'));
    if (EV.axisKind(b.info) === 'log') parts.push(T('heure du journal, non recalée'));
    if (echo.layout.depth[b.key]) parts.push(T('profondeur zoomée'));
    return parts.join(' · ');
  }
  function echoAlignText(info) {
    const al = info.alignment;
    let t = F(T('Recalage : {0}'), echoMethod(al));
    if (al && al.hb_navigation && al.u95_s !== null) t += ' · ± ' + fixedFmt(al.u95_s, 3) + ' s (95 %)';
    if (al && !al.hb_navigation) t += ' · ' + T('heures et positions du journal');
    t += ' · ' + F(T('durée {0}'), durFmt(info.t1_us - info.t0_us));
    if (info.live) {
      t += ' · ' + F(T('{0} pings reçus'), info.pings);
      if (info.no_nav) t += ' · ' + F(T('{0} sans navigation'), info.no_nav);
      if (info.dropped) t += ' · ' + F(T('{0} oubliés (mémoire)'), info.dropped);
      if (!info.channels.length) t += ' · ' + T('En attente des pings du sonar…');
    }
    return t;
  }

  // liste « Journaux » (Q65 a) : une case par journal, sous chaque journal coché une case par voie
  function echoLogList() {
    const box = el('div', { class: 'loglist' }, el('h3', null, T('Journaux')));
    const kinds = echo.checked.map(echoKind);
    echo.alignEls = new Map();
    for (const e of echo.entries) {
      const on = echo.checked.includes(e.id);
      const kind = echoKind(e.id);
      const others = kinds.filter((k, i) => echo.checked[i] !== e.id);
      const allowed = on || EV.canAdd(others, kind);
      const cb = el('input', { type: 'checkbox', disabled: !e.found || !allowed });
      cb.checked = on;
      cb.addEventListener('change', () => echoToggle(e.id, cb.checked));
      const tags = [];
      if (e.live) tags.push(T('en direct'));
      if (e.simulated) tags.push(T('SIMULATION'));
      if (!e.found) tags.push(T('introuvable'));
      const row = el('div', { class: 'logrow' }, lbl(cb, e.file + (tags.length ? ' · ' + tags.join(' · ') : '')));
      if (kind === 'rel' && (on ? echo.checked.length === 1 : !allowed) && e.found)
        row.append(el('span', { class: 'muted' }, T('sans date : à montrer seul')));
      box.append(row);
      if (!on) continue;
      const sub = el('div', { class: 'sub' });
      const info = echo.infos.get(e.id);
      if (echo.errs.get(e.id)) sub.append(el('p', { class: 'errors' }, echo.errs.get(e.id)));
      if (info) {
        for (const ch of EV.sortChannels(info.channels)) {
          const key = EV.bandKey(echo.session, e.id, ch.channel);
          const v = el('input', { type: 'checkbox' });
          v.checked = !echo.layout.hidden.includes(key);
          v.addEventListener('change', () => echoHide(key, !v.checked));
          sub.append(lbl(v, echoChanName(ch.chan) + (ch.f_khz ? ' · ' + numFmt(ch.f_khz) + ' ' + T('kHz') : '')));
        }
        const a = el('p', { class: 'muted' }, echoAlignText(info));
        echo.alignEls.set(e.id, a);
        sub.append(a);
      } else if (!echo.errs.get(e.id)) {
        sub.append(el('span', { class: 'muted' }, '…'));
      }
      box.append(sub);
    }
    return box;
  }
  function echoHide(key, hide) {
    const L = echo.layout;
    L.hidden = L.hidden.filter((k) => k !== key);
    if (hide) L.hidden.push(key);
    echoSave(true);
    echo.built = false;
    echoRender();
  }

  function echoRender() {
    const card = $('echoCard');
    if (!card || !echo.opened) return;
    if (echo.built) { echoInfoText(); return; }  // état reçu : bandes inchangées
    const parts = [];
    const sess = el('select', { title: T('Session') }, echo.sessions.map((n) => el('option', { value: n }, n)));
    sess.value = echo.session;
    sess.addEventListener('change', () => {  // une session à la fois (Q65 c)
      echo.session = sess.value;
      echo.loaded = false;
      echo.checked = [];
      echo.infos.clear();
      echo.cursor = null;
      echo.view = null;
      echoOpen();
    });
    const pal = el('select', { title: T('Palette') }, [['amber', T('Ambre')], ['gray', T('Gris')]].map(([v, t]) => el('option', { value: v }, t)));
    pal.value = echo.pal;
    pal.addEventListener('change', () => { echo.pal = pal.value; store(ECHO_PAL_KEY, pal.value); echoDraw(true); });
    const lines = el('input', { type: 'checkbox' });
    lines.checked = echo.lines;
    lines.addEventListener('change', () => { echo.lines = lines.checked; echoDraw(true); });
    const marks = el('input', { type: 'checkbox' });
    marks.checked = echo.showContacts;
    marks.addEventListener('change', () => { echo.showContacts = marks.checked; echoDraw(false); });
    parts.push(el('div', { class: 'bar' },
      echo.sessions.length ? lbl(T('Session'), sess) : null,
      lbl(T('Palette'), pal), lbl(lines, T("Fonds (écran : trait plein ; lu sur l'image : pointillé)")),
      lbl(marks, T('Contacts')),
      el('button', { type: 'button', onclick: echoOpen }, T('Actualiser')),
      el('button', { type: 'button', onclick: () => {
        echo.layout = EV.resetLayout(echo.layout);
        echoSave(true);
        echo.built = false;
        echoRender();
      } }, T('Disposition par défaut'))));
    if (!echo.loaded) parts.push(el('p', { class: 'muted' }, '…'));
    else if (!echo.sessions.length && !echo.entries.length)
      parts.push(el('p', { class: 'muted' }, T('Aucun journal relu : lancer « hydrobridge sonar <session> <journal> » sur cette machine.')));
    if (echo.msg) parts.push(el('p', { class: 'errors' }, echo.msg));
    if (echo.entries.length) parts.push(echoLogList());
    echo.bands = [];
    echo.timeBar = null;
    const list = echoBandList();
    if (echo.loaded && echo.entries.length && !echo.checked.length) parts.push(el('p', { class: 'muted' }, T('Aucun journal coché.')));
    if (list.length) {
      const bands = el('div', { class: 'bands' });
      for (const x of list) {
        const height = echo.layout.heights[x.key] || EV.defaultHeight(x.ch.chan);
        const cv = el('canvas', { height: String(height) });
        cv.style.height = height + 'px';
        const label = el('span', { class: 'label' });
        const grip = el('span', { class: 'grip', title: T('Glisser pour déplacer la bande') }, '⠿');
        const tools = el('div', { class: 'name' }, grip, label,
          el('button', { type: 'button', title: T('Monter'), onclick: () => echoMove(x.key, -1) }, '▲'),
          el('button', { type: 'button', title: T('Descendre'), onclick: () => echoMove(x.key, 1) }, '▼'),
          el('button', { type: 'button', title: T('Cacher cette bande'), onclick: () => echoHide(x.key, true) }, '✕'));
        const hgrip = el('div', { class: 'hgrip', title: T('Tirer pour changer la hauteur (double-clic : hauteur de départ)') });
        const box = el('div', { class: 'band' }, tools, cv, hgrip);
        const band = Object.assign(x, { cv, box, label, height, img: null, imgT0: 0, imgT1: 0, imgTop: 0, imgBottom: 1,
                                        shown: null, want: '', url: '' });
        echo.bands.push(band);
        bands.append(box);
        echoPointer(band);
        echoHeightGrip(band, hgrip);
        echoGrip(band, grip, bands);
      }
      parts.push(bands);
      parts.push(el('p', { class: 'muted help' }, T('Maj + molette : zoom de la profondeur · Maj + glisser : déplacer · double-clic : bande entière')));
      const tb = el('canvas', { class: 'time', height: '40' });
      echoTimeBar(tb);
      parts.push(tb);
      parts.push(el('div', { class: 'nav' },
        el('button', { type: 'button', title: T('Écran précédent (flèche gauche)'), onclick: () => echoShift(-1) }, '◀'),
        el('button', { type: 'button', title: T('Zoom arrière (−)'), onclick: () => echoZoom(2, 0.5) }, '−'),
        el('span', { id: 'echoSpan', class: 'grow' }),
        el('button', { type: 'button', title: T('Zoom avant (+)'), onclick: () => echoZoom(0.5, 0.5) }, '+'),
        el('button', { type: 'button', onclick: () => { const e = EV.extent(echoShown()); if (e) { echo.view = { t0: e.t0, t1: e.t1 }; echoDraw(false); } } }, T('Tout')),
        el('button', { type: 'button', title: T('Écran suivant (flèche droite)'), onclick: () => echoShift(1) }, '▶')));
      parts.push(el('div', { id: 'echoCursor', class: 'cursor' }));
    }
    parts.push(el('div', { id: 'seabedBox', class: 'contacts' }));
    parts.push(el('div', { id: 'targetBox', class: 'contacts' }));
    parts.push(el('div', { id: 'contactBox', class: 'contacts' }));
    card.replaceChildren(...parts);
    echo.built = true;
    contactsRender();
    targetsRender();
    if (seabed.session !== echo.session) seabedLoad(); else seabedRender();
    if (list.length) { echoCursorText(); echoDraw(false); }  // largeur des bandes lue tout de suite
  }

  function echoInfoText() {
    for (const [id, a] of echo.alignEls) {
      const info = echo.infos.get(id);
      if (info && a.isConnected) a.textContent = echoAlignText(info);
    }
  }

  // ordre des bandes : ▲ ▼ (Q65 b), éléments déplacés sans refaire les images
  function echoMove(key, d) {
    const shown = echo.bands.map((b) => b.key);
    echo.layout.order = EV.moveBy(echo.layout.order.length ? echo.layout.order : shown, shown, key, d);
    echoSave(true);
    echoReorder();
  }
  function echoReorder() {
    const keys = EV.orderBands(echo.bands.map((b) => b.key), echo.layout.order);
    echo.bands = keys.map((k) => echo.bands.find((b) => b.key === k));
    const parent = echo.bands.length ? echo.bands[0].box.parentNode : null;
    if (parent) for (const b of echo.bands) parent.append(b.box);
  }
  // prise ⠿ : bande glissée (souris ou doigt) parmi les autres
  function echoGrip(band, grip, parent) {
    let drag = null;
    grip.addEventListener('pointerdown', (e) => {
      grip.setPointerCapture(e.pointerId);
      drag = { id: e.pointerId };
      band.box.classList.add('dragging');
      e.preventDefault();
    });
    grip.addEventListener('pointermove', (e) => {
      if (!drag || drag.id !== e.pointerId) return;
      const others = echo.bands.filter((b) => b !== band);
      const mids = others.map((b) => { const r = b.box.getBoundingClientRect(); return r.top + r.height / 2; });
      const to = EV.dropIndex(mids, e.clientY);
      const before = others[to] ? others[to].box : null;
      if (band.box.nextSibling !== before || (before === null && parent.lastChild !== band.box)) parent.insertBefore(band.box, before);
    });
    const end = (e) => {
      if (!drag || drag.id !== e.pointerId) return;
      drag = null;
      band.box.classList.remove('dragging');
      const shown = [...parent.children].map((c) => (echo.bands.find((b) => b.box === c) || {}).key).filter((k) => k);
      const rest = echo.layout.order.filter((k) => !shown.includes(k));
      echo.layout.order = shown.concat(rest);
      echoSave(true);
      echoReorder();
    };
    grip.addEventListener('pointerup', end);
    grip.addEventListener('pointercancel', end);
  }
  // poignée sous la bande : tirer pour la hauteur (Q62 b, Q65 f) ; double-clic ou double appui : hauteur de départ
  function echoHeightGrip(band, g) {
    let drag = null, lastTap = null;
    g.addEventListener('pointerdown', (e) => {
      g.setPointerCapture(e.pointerId);
      drag = { id: e.pointerId, y: e.clientY, x: e.clientX, h: band.height, moved: false };
      e.preventDefault();
    });
    g.addEventListener('pointermove', (e) => {
      if (!drag || drag.id !== e.pointerId) return;
      const dy = e.clientY - drag.y;
      if (Math.abs(dy) > 3) drag.moved = true;
      if (!drag.moved) return;
      echoSetHeight(band, EV.clampHeight(drag.h + dy));
    });
    const end = (e) => {
      if (!drag || drag.id !== e.pointerId) return;
      const tap = { t: performance.now(), x: e.clientX, y: e.clientY };
      if (drag.moved) {
        echo.layout.heights[band.key] = band.height;
        lastTap = null;
      } else if (EV.isDoubleTap(lastTap, tap)) {
        delete echo.layout.heights[band.key];
        echoSetHeight(band, EV.defaultHeight(band.ch.chan));
        lastTap = null;
      } else {
        lastTap = tap;
      }
      drag = null;
      echoSave(true);
    };
    g.addEventListener('pointerup', end);
    g.addEventListener('pointercancel', end);
  }
  function echoSetHeight(band, h) {
    band.height = h;
    band.cv.style.height = h + 'px';
    echoDraw(false);
  }

  // profondeur montrée d'une bande : zoom gardé, sinon échelle de la dernière image (automatique), sinon voie entière
  function echoDepth(b) {
    const full = EV.fullRange(b.ch);
    const z = echo.layout.depth[b.key];
    if (z) return EV.clampDepth(z, full);
    return b.shown || full;
  }
  function echoSetDepth(b, r) {
    echo.layout.depth[b.key] = { top: r.top, bottom: r.bottom };
    echoSave(false);
    echoDraw(false);
  }
  function echoAutoDepth(b) {
    if (!echo.layout.depth[b.key]) return;
    delete echo.layout.depth[b.key];
    echoSave(true);
    echoDraw(false);
  }

  function echoShift(dir) {
    if (!echo.view) return;
    const span = echo.view.t1 - echo.view.t0;
    echo.view = { t0: echo.view.t0 + dir * span, t1: echo.view.t1 + dir * span };
    echoDraw(false);
  }
  // facteur `k` sur la largeur, autour de la fraction `at` (0 : bord gauche, 1 : bord droit)
  function echoZoom(k, at) {
    if (!echo.view) return;
    echo.view = EV.zoomTime(echo.view, k, at);
    echoDraw(false);
  }

  // Dessin : image reçue placée à son heure et à sa profondeur (aperçu immédiat pendant un glissement ou un zoom),
  // images de la vue seulement, demandées 150 ms après le dernier changement
  function echoDraw(refetch) {
    if (!echo.bands.length || !echo.view) return;
    const shown = echoShown();
    const ext = EV.extent(shown);
    if (!ext) return;
    echo.view = EV.clampView(echo.view, ext, EV.minSpan(shown));
    const v = echo.view;
    const night = document.documentElement.dataset.theme === 'night';
    const pal = night ? 'night' : echo.pal;
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    for (const b of echo.bands) {
      const w = Math.max(50, Math.min(2048, Math.round(b.cv.clientWidth * dpr)));
      const h = Math.max(20, Math.min(1024, Math.round(b.height * dpr)));
      if (b.cv.width !== w || b.cv.height !== h) { b.cv.width = w; b.cv.height = h; }
      let t0 = Math.round(EV.toLog(b.info, v.t0)), t1 = Math.round(EV.toLog(b.info, v.t1));
      if (t1 <= t0) t1 = t0 + 1;
      const q = { session: echo.session, log: b.id, ch: b.ch.channel, t0, t1, w, h, pal, lines: echo.lines ? 1 : 0 };
      const z = echo.layout.depth[b.key];
      if (z) { const r = echoDepth(b); q.top = r.top; q.bottom = r.bottom; } else q.auto = 1;
      b.url = 'echogram.png?' + new URLSearchParams(q).toString();
      if (refetch) b.want = '';
      b.label.textContent = echoBandLabel(b);
      echoPaint(b);
    }
    echoTimeBarDraw();
    const sp = $('echoSpan');
    if (sp) sp.textContent = echoTimeText(v.t0) + ' → ' + echoTimeText(v.t1) + ' (' + fixedFmt((v.t1 - v.t0) / 1e6, 1) + ' s)';
    if (!echo.bands.some((b) => b.want !== b.url)) return;
    clearTimeout(echo.timer);
    echo.timer = setTimeout(() => {
      for (const b of echo.bands) {
        if (b.want === b.url) continue;
        const url = b.url, t0 = echo.view.t0, t1 = echo.view.t1;
        b.want = url;
        let range = null;
        fetch(url, { cache: 'no-store' }).then((r) => {
          if (!r.ok) throw new Error(String(r.status));
          const x = String(r.headers.get('X-Echo-Range') || '').split(' ').map(Number);
          if (x.length === 2 && isFinite(x[0]) && isFinite(x[1]) && x[1] > x[0]) range = { top: x[0], bottom: x[1] };
          return r.blob();
        }).then((blob) => createImageBitmap(blob)).then((img) => {  // sans adresse blob: (img-src de la page)
          if (b.want !== url) { img.close(); return; }
          const r = range || echoDepth(b);
          if (b.img) b.img.close();
          Object.assign(b, { img, imgT0: t0, imgT1: t1, imgTop: r.top, imgBottom: r.bottom });
          if (!echo.layout.depth[b.key]) b.shown = r;  // échelle automatique : celle de l'image
          echoPaint(b);
        }).catch(() => { if (b.want === url) b.want = ''; });
      }
    }, 150);
  }

  function echoPaint(b) {
    const ctx = b.cv.getContext('2d');
    const W = b.cv.width, H = b.cv.height, v = echo.view, span = v.t1 - v.t0;
    const d = echoDepth(b), ds = d.bottom - d.top;
    ctx.fillStyle = '#000';
    ctx.fillRect(0, 0, W, H);
    if (b.img) {
      const x = (b.imgT0 - v.t0) / span * W, w = (b.imgT1 - b.imgT0) / span * W;
      const y = (b.imgTop - d.top) / ds * H, h = (b.imgBottom - b.imgTop) / ds * H;
      ctx.imageSmoothingEnabled = false;
      ctx.drawImage(b.img, x, y, w, h);
    }
    const night = document.documentElement.dataset.theme === 'night';
    const ink = night ? '#c0331f' : '#ffffff';
    const dpr = W / Math.max(1, b.cv.clientWidth);
    ctx.font = Math.round(12 * dpr) + 'px system-ui, sans-serif';
    ctx.fillStyle = ink;
    ctx.strokeStyle = ink;
    ctx.globalAlpha = 0.8;
    ctx.textAlign = 'right';
    // graduations de l'ordonnée (m) : haut, milieu, bas ; latéral : 0 au milieu s'il est dans la bande
    const marks = b.ch.chan >= 3 && d.top < 0 && d.bottom > 0 ? [d.top, 0, d.bottom] : [d.top, (d.top + d.bottom) / 2, d.bottom];
    for (const m of marks) {
      const y = (m - d.top) / ds * H;
      ctx.fillRect(W - 6 * dpr, Math.min(H - 1, Math.max(0, y)), 6 * dpr, 1);
      ctx.textBaseline = y < 12 * dpr ? 'top' : (y > H - 12 * dpr ? 'bottom' : 'middle');
      ctx.fillText(numFmt(Math.abs(m), ds < 5 ? 2 : 1) + ' m', W - 9 * dpr, Math.min(H, Math.max(0, y)));
    }
    if (b.ch.chan === 5 && d.top < 0 && d.bottom > 0) {
      const y0 = -d.top / ds * H;
      ctx.textAlign = 'left';
      ctx.textBaseline = 'bottom';
      ctx.fillText(T('bâbord'), 6 * dpr, y0 - 3 * dpr);
      ctx.textBaseline = 'top';
      ctx.fillText(T('tribord'), 6 * dpr, y0 + 3 * dpr);
    }
    contactsPaint(b, ctx, W, H, dpr, ink);
    if (echo.cursor) {  // curseur : trait vertical sur toutes les bandes, à la même heure de l'axe
      const x = (echo.cursor.t - v.t0) / span * W;
      if (x >= 0 && x <= W) { ctx.globalAlpha = 1; ctx.fillRect(Math.round(x), 0, Math.max(1, Math.round(dpr)), H); }
    }
    ctx.globalAlpha = 1;
  }

  // Bandes : glisser = déplacer dans le temps ; Maj + glisser = déplacer en profondeur ; clic = curseur ; double-clic
  // ou double appui = échelle automatique ; molette = zoom du temps ; Maj + molette = zoom de la profondeur ; deux
  // doigts : pincement du temps ou de la profondeur, selon le sens du geste (Q65 e)
  function echoPointer(band) {
    const cv = band.cv;
    const pts = new Map();
    let start = null, two = null, lastTap = null;
    const at = (e) => ({ x: e.clientX, y: e.clientY });
    // clic droit, ou appui long de 0,6 s sans bouger : menu (T19e, Q69 a)
    let hold = null;
    const stopHold = () => { clearTimeout(hold); hold = null; };
    cv.addEventListener('contextmenu', (e) => {
      e.preventDefault();
      if (e.pointerType !== 'touch' && !pts.size) contactMenu(band, e.clientX, e.clientY);
    });
    cv.addEventListener('pointerdown', (e) => {
      if (e.pointerType === 'mouse' && e.button !== 0) return;
      stopHold();
      if (e.pointerType !== 'mouse' && !pts.size)
        hold = setTimeout(() => {
          hold = null;
          if (!start || start.moved || pts.size !== 1) return;
          const p = [...pts.values()][0];
          start = null;  // ni curseur ni glissement au lever du doigt
          contactMenu(band, p.x, p.y);
        }, 600);
      else if (pts.size) stopHold();
      cv.setPointerCapture(e.pointerId);
      pts.set(e.pointerId, at(e));
      if (pts.size === 1) {
        start = { x: e.clientX, y: e.clientY, view: echo.view, depth: echoDepth(band), shift: e.shiftKey, moved: false };
        two = null;
      } else if (pts.size === 2) {
        const [a, b] = [...pts.values()];
        two = { a0: a, b0: b, view: echo.view, depth: echoDepth(band), mode: null };
        start = null;
      }
    });
    cv.addEventListener('pointermove', (e) => {
      if (!pts.has(e.pointerId)) return;
      pts.set(e.pointerId, at(e));
      const r = cv.getBoundingClientRect();
      if (two && pts.size === 2) {
        const [a, b] = [...pts.values()];
        two.mode = two.mode || EV.twoFingerMode(two.a0, two.b0, a, b);
        if (!two.mode || !two.view) return;
        const m0 = { x: (two.a0.x + two.b0.x) / 2, y: (two.a0.y + two.b0.y) / 2 }, m = { x: (a.x + b.x) / 2, y: (a.y + b.y) / 2 };
        if (two.mode === 'time') {
          const k = Math.max(10, Math.abs(two.a0.x - two.b0.x)) / Math.max(10, Math.abs(a.x - b.x));
          const z = EV.zoomTime(two.view, k, (m0.x - r.left) / r.width);
          const dt = -(m.x - m0.x) / r.width * (z.t1 - z.t0);
          echo.view = { t0: z.t0 + dt, t1: z.t1 + dt };
          echoDraw(false);
        } else {
          const full = EV.fullRange(band.ch);
          const k = Math.max(10, Math.abs(two.a0.y - two.b0.y)) / Math.max(10, Math.abs(a.y - b.y));
          const z = EV.zoomDepth(two.depth, k, (m0.y - r.top) / r.height, full);
          echoSetDepth(band, EV.panDepth(z, -(m.y - m0.y) / r.height * (z.bottom - z.top), full));
        }
        return;
      }
      if (!start || !start.view) return;
      const dx = e.clientX - start.x, dy = e.clientY - start.y;
      if (Math.hypot(dx, dy) > (e.pointerType === 'mouse' ? 4 : 8)) { start.moved = true; stopHold(); }
      if (!start.moved) return;
      if (start.shift) {  // Maj + glisser : profondeur
        const span = start.depth.bottom - start.depth.top;
        echoSetDepth(band, EV.panDepth(start.depth, -dy / r.height * span, EV.fullRange(band.ch)));
        return;
      }
      const dt = -dx / r.width * (start.view.t1 - start.view.t0);
      echo.view = { t0: start.view.t0 + dt, t1: start.view.t1 + dt };
      echoDraw(false);
    });
    const up = (e) => {
      if (!pts.has(e.pointerId)) return;
      stopHold();
      pts.delete(e.pointerId);
      if (pts.size > 0) { start = null; return; }
      if (two) { two = null; lastTap = null; echoSave(true); return; }
      if (start && !start.moved) {
        const r = cv.getBoundingClientRect();
        const tap = { t: performance.now(), x: e.clientX, y: e.clientY };
        if (EV.isDoubleTap(lastTap, tap)) { lastTap = null; echoAutoDepth(band); }
        else {
          lastTap = tap;
          echoCursor(band, echo.view.t0 + (e.clientX - r.left) / r.width * (echo.view.t1 - echo.view.t0));
        }
      } else if (start && start.shift) {
        echoSave(true);
      }
      start = null;
    };
    cv.addEventListener('pointerup', up);
    cv.addEventListener('pointercancel', up);
    cv.addEventListener('wheel', (e) => {
      e.preventDefault();
      const r = cv.getBoundingClientRect();
      if (e.shiftKey) {  // Maj + molette : profondeur (le navigateur peut donner le défilement en horizontal)
        const d = e.deltaY || e.deltaX;
        if (!d) return;
        echoSetDepth(band, EV.zoomDepth(echoDepth(band), d > 0 ? 1.25 : 0.8, (e.clientY - r.top) / r.height, EV.fullRange(band.ch)));
        return;
      }
      if (!e.deltaY) return;
      echoZoom(e.deltaY > 0 ? 1.25 : 0.8, (e.clientX - r.left) / r.width);
    }, { passive: false });
  }

  function echoCursor(band, t) {
    echo.cursor = { t: Math.round(t), log: band.id, chan: band.ch.chan, info: null };
    echoDraw(false);
    echoCursorText();
    const info = band.info;
    call('sonar_cursor', { session: echo.session, log: band.id, channel: band.ch.channel, t_us: Math.round(EV.toLog(info, t)) }).then((r) => {
      if (!echo.cursor || echo.cursor.log !== band.id || r.type !== 'sonar_cursor') { if (r.message) { echo.msg = r.message; } return; }
      echo.cursor.t = EV.toAxis(info, r.t_log_us);  // ping le plus proche
      echo.cursor.info = r;
      echoDraw(false);
      echoCursorText();
    });
  }
  function echoCursorText() {
    const box = $('echoCursor');
    if (!box) return;
    const c = echo.cursor;
    if (!c) { box.replaceChildren(el('span', { class: 'muted' }, T('Cliquer sur une bande pour poser le curseur.'))); return; }
    const r = c.info;
    if (!r) { box.replaceChildren(el('span', { class: 'muted' }, '…')); return; }
    const rows = [];
    rows.push([T('Heure'), r.t_gnss_us !== null ? utcFmt(r.t_gnss_us, true) + ' UTC ' + (r.alignment === 'live' ? T('(GNSS)') : T('(GNSS, recalée)'))
      : echoTimeText(r.t_log_us, true)]);
    const p = r.position;
    let pos = '—';
    if (p.lat !== null && p.lat !== undefined) {
      const ll = (v, a, b) => numFmt(Math.abs(v), 6) + '° ' + (v >= 0 ? a : b);
      pos = ll(p.lat, T('N'), T('S')) + ' ' + ll(p.lon, T('E'), T('O'));
      pos += ' · ' + ({ hydrobridge: p.transducer ? T('navigation de HydroBridge, transducteur') : T('navigation de HydroBridge, point de position GNSS'),
                         log: T('position du journal'), log_pending: T('position du journal (navigation de HydroBridge en lecture…)') }[p.source] || '');
    } else if (p.source === 'pending') {
      pos = T('navigation de HydroBridge en lecture…');
    }
    rows.push([T('Position'), pos]);
    if (r.chan <= 2) {
      let d = r.depth_m !== null ? numFmt(r.depth_m, 2) + ' m (' + T('écran') + ')' : T("fond non trouvé par l'écran");
      if (r.pick_m !== null) d += ' · ' + numFmt(r.pick_m, 2) + ' m (' + T("lu sur l'image") + ')';
      rows.push([T('Profondeur sous le transducteur'), d]);
    }
    rows.push([T('Fréquence'), r.f_khz !== null ? numFmt(r.f_khz) + ' ' + T('kHz') : '—']);
    rows.push([T('Portée'), numFmt(r.upper_m, 1) + ' → ' + numFmt(r.lower_m, 1) + ' m · ' + F(T('{0} échantillons'), r.samples)]);
    const info = echo.infos.get(c.log);
    rows.push([T('Ping'), (info ? info.file + ' · ' : '') + echoChanName(r.chan) + (r.ping >= 0 ? ' · n° ' + r.ping : '') +
      (info && info.simulated ? ' · ' + T('SIMULATION') : '')]);
    if (r.origin === 'map' && r.distance_m !== undefined)
      rows.push([T('Carte'), F(T('ping le plus proche du point choisi dans BathyView, à {0} m'), numFmt(r.distance_m, 1))]);
    const clear = el('button', { type: 'button', onclick: () => {
      echo.cursor = null;
      echoDraw(false);
      echoCursorText();
      call('cursor_clear');
    } }, T('Retirer le curseur'));
    box.replaceChildren(kv(rows), el('div', { class: 'bar' }, clear));
  }

  // ---------------------------------------------------------------- contacts (T19e, A-VALIDER Q69)
  // Clic droit ou appui long sur une bande latérale : menu ; fenêtre avec loupe (ombre mesurée par deux traits, hauteur
  // calculée par le service) ; liste sous les bandes ; symboles sur les bandes. Ajout, modification et suppression :
  // appareils appairés ; lecture libre.
  function kindName(k) {
    return { wreck: T('Épave'), rock: T('Roche'), structure: T('Structure'), other: T('Autre') }[k] || k;
  }
  function approx(v) { return '≈ ' + numFmt(v, 1) + ' m'; }
  function posText(lat, lon) {
    return numFmt(Math.abs(lat), 6) + '° ' + (lat >= 0 ? T('N') : T('S')) + ' ' + numFmt(Math.abs(lon), 6) + '° ' +
      (lon >= 0 ? T('E') : T('O'));
  }
  function contactsLoad() {
    if (!echo.opened || !connected) return;
    const session = echo.session;
    call('contact_list', { session }).then((r) => {
      if (r.type !== 'contact_list' || session !== echo.session) return;
      echo.contacts = r.contacts;
      echo.targets = EV.targetsLeft(echo.targets, r.contacts);
      contactsRender();
      targetsRender();
      for (const b of echo.bands) if (echo.view) echoPaint(b);
    });
  }
  function contactsVisible() {
    return EV.contactsShown(echo.contacts, echo.session, echo.entries.filter((e) => e.live).map((e) => e.id));
  }
  function contactEntry(c) {
    const e = echoEntry(c.log);
    return e && e.found && (e.live || c.session === echo.session) ? e : null;
  }
  function contactsRender() {
    const box = $('contactBox');
    if (!box) return;
    const list = contactsVisible();
    const parts = [el('h3', null, T('Contacts'))];
    if (!list.length) {
      parts.push(el('p', { class: 'muted' }, T('Aucun contact : clic droit (ou appui long) sur une bande latérale.')));
      box.replaceChildren(...parts);
      return;
    }
    const names = [...new Set(list.map((c) => c.session))];
    parts.push(el('div', { class: 'bar' }, names.map((n) => el('a', { class: 'btn', download: '',
      href: 'contacts.gpx?' + new URLSearchParams({ session: n, lang }).toString() },
    T('Exporter GPX') + (names.length > 1 ? ' · ' + n : '')))));
    parts.push(el('p', { class: 'muted help' }, T('Le fichier contient tous les contacts de la session, aussi ceux rejetés dans BathyView.')));
    const may = canCommand();
    const rows = list.map((c) => el('tr', c.id === echo.selected ? { class: 'sel' } : null,
      el('td', null, c.label + (c.simulated ? ' · ' + T('SIMULATION') : '')), el('td', null, kindName(c.kind)),
      el('td', null, utcFmt(c.t_us) + (c.log_position ? '' : ' UTC')),
      el('td', { class: 'num' }, c.height_m === null ? '—' : approx(c.height_m)), el('td', null, c.file),
      el('td', null, el('button', { type: 'button', disabled: !contactEntry(c), onclick: () => contactSee(c) }, T('Voir')), ' ',
        el('button', { type: 'button', disabled: !may, onclick: () => contactDialog(null, c) }, T('Modifier')), ' ',
        el('button', { type: 'button', class: 'danger', disabled: !may, onclick: () => contactDelete(c) }, T('Supprimer')))));
    parts.push(el('table', null, el('tr', null, [T('Nom'), T('Type'), T('Heure'), T('Hauteur'), T('Journal'), ''].map((h, k) => el('th', k === 3 ? { class: 'num' } : null, h))), rows));
    box.replaceChildren(...parts);
  }
  // journal du contact coché, vue centrée sur lui
  function contactSee(c) {
    if (!contactEntry(c)) return;
    echoGo({ contact: c.id || c.key, log: c.log, session: echo.session, t_log_us: c.t_log_us, chan: c.chan }, c);
    contactsRender();
    targetsRender();
  }
  function echoGo(m, c) {
    const info = echo.infos.get(c.log);
    const key = EV.bandKey(echo.session, c.log, c.channel);
    if (echo.layout.hidden.includes(key)) {  // voie cachée : remontrée
      echo.layout.hidden = echo.layout.hidden.filter((k) => k !== key);
      echoSave(true);
      echo.built = false;
      echoRender();
    }
    if (info) {
      echoApply(m);
    } else {
      echo.follow = m;
      echoSetChecked(echo.checked.concat([c.log]), c.log);
      echoKeepChecked();
      for (const x of [...echo.infos.keys()]) if (!echo.checked.includes(x)) echo.infos.delete(x);
      echoLoad(echo.checked, false);
    }
  }
  function contactDelete(c) {
    if (!confirm(F(T("Supprimer le contact « {0} » ? Il sera aussi retiré de BathyView, sauf s'il y a été validé ou rejeté."), c.label))) return;
    call('contact_delete', { session: c.session, id: c.id }).then((r) => { showCmdError(r); contactsLoad(); });
  }
  // place des contacts sur une bande (pixels du canevas)
  function contactMarks(b, W, H) {
    if (!echo.showContacts || !echo.view || !EV.isSide(b.ch.chan)) return [];
    const v = echo.view, d = echoDepth(b), out = [];
    for (const c of contactsVisible()) {
      if (c.log !== b.id || c.channel !== b.ch.channel || (c.session !== echo.session && !b.info.live)) continue;
      const x = (EV.toAxis(b.info, c.t_log_us) - v.t0) / (v.t1 - v.t0) * W;
      const y = (EV.slantToY(b.ch, c.slant_m) - d.top) / (d.bottom - d.top) * H;
      if (x >= 0 && x <= W && y >= 0 && y <= H) out.push({ x, y, c });
    }
    return out;
  }
  function targetsPaint(b, ctx, W, H, dpr, ink) {  // suggestions : cercles en pointillé, sans nom
    if (!echo.view || !EV.isSide(b.ch.chan)) return;
    const v = echo.view, d = echoDepth(b);
    for (const t of echo.targets) {
      if (t.log !== b.id || t.channel !== b.ch.channel || t.session !== echo.session) continue;
      const x = (EV.toAxis(b.info, t.t_log_us) - v.t0) / (v.t1 - v.t0) * W;
      const y = (EV.slantToY(b.ch, t.slant_m) - d.top) / (d.bottom - d.top) * H;
      if (!(x >= 0 && x <= W && y >= 0 && y <= H)) continue;
      for (const [w, c] of [[4, '#000'], [2, ink]]) {
        ctx.setLineDash([4 * dpr, 3 * dpr]);
        ctx.lineWidth = w * dpr;
        ctx.strokeStyle = c;
        ctx.beginPath();
        ctx.arc(x, y, (t.key === echo.selected ? 13 : 10) * dpr, 0, 2 * Math.PI);
        ctx.stroke();
      }
      ctx.setLineDash([]);
    }
  }
  function contactsPaint(b, ctx, W, H, dpr, ink) {
    const night = document.documentElement.dataset.theme === 'night';
    ctx.globalAlpha = 1;
    targetsPaint(b, ctx, W, H, dpr, night ? ink : '#ffd54f');
    ctx.textBaseline = 'middle';
    for (const m of contactMarks(b, W, H)) {
      const r = (m.c.id === echo.selected ? 9 : 6) * dpr;
      ctx.beginPath();
      ctx.arc(m.x, m.y, r, 0, 2 * Math.PI);
      ctx.lineWidth = 4 * dpr;
      ctx.strokeStyle = '#000';
      ctx.stroke();
      ctx.lineWidth = 2 * dpr;
      ctx.strokeStyle = night ? ink : '#ff9d2e';
      ctx.stroke();
      const right = m.x < W * 0.7;
      ctx.textAlign = right ? 'left' : 'right';
      const tx = m.x + (right ? 1 : -1) * (r + 5 * dpr);
      ctx.lineWidth = 3 * dpr;
      ctx.strokeStyle = '#000';
      ctx.strokeText(m.c.label, tx, m.y);
      ctx.fillStyle = night ? ink : '#ffffff';
      ctx.fillText(m.c.label, tx, m.y);
    }
    ctx.fillStyle = ink;
  }

  // ---------------------------------------------------------------- recherche d'objets (T19k, A-VALIDER Q72 d à h)
  // Sur demande, sur les journaux relus cochés, tronçon par tronçon ; suggestions gardées par cette page seulement.
  function targetLogs() {
    return echo.checked.filter((id) => {
      const i = echo.infos.get(id);
      return i && !i.live && !id.startsWith(ECHO_LIVE_IDS) && i.channels.some((c) => EV.isSide(c.chan));
    });
  }
  async function targetsSearch() {
    const run = { session: echo.session }, logs = targetLogs(), found = [];
    if (!logs.length || echo.search) return;
    echo.search = run;
    echo.searchMsg = '';
    let failed = '';
    const text = (v) => { const p = $('targetState'); if (p) p.textContent = F(T('Recherche en cours : {0} %'), numFmt(v)); };
    targetsRender();
    text(0);
    for (let k = 0; k < logs.length && !failed; ++k) {
      for (let from = 0, more = true; more;) {
        const r = await call('targets_find', { session: run.session, log: logs[k], mode: echo.searchMode, from });
        if (echo.search !== run || echo.session !== run.session) { if (echo.search === run) echo.search = null; targetsRender(); return; }
        if (r.type !== 'targets_find') { failed = r.message || T('recherche interrompue'); break; }
        for (const t of r.targets) found.push(Object.assign(t, { session: run.session, simulated: r.simulated, key: t.log + '/' + t.channel + '/' + t.t_log_us + '/' + t.slant_m }));
        more = r.next < r.total && r.next > from;
        from = r.next;
        text((k + (r.total ? r.next / r.total : 1)) / logs.length * 100);
      }
    }
    echo.search = null;
    echo.searchMsg = failed;
    if (!failed) {
      echo.searched = true;
      echo.targets = EV.targetsLeft(EV.mergeTargets(found), echo.contacts);
    }
    targetsRender();
    echoDraw(false);
  }
  function targetsRender() {
    const box = $('targetBox');
    if (!box) return;
    const logs = targetLogs(), list = echo.targets.filter((t) => t.session === echo.session && echo.checked.includes(t.log));
    if (!logs.length && !list.length) { box.replaceChildren(); return; }
    const mode = el('select', { title: T('Réglage de la recherche'), disabled: !!echo.search, onchange: () => {
      echo.searchMode = mode.value;
      store(SEARCH_KEY, mode.value);
    } }, el('option', { value: 'careful' }, T('Prudente')), el('option', { value: 'sensitive' }, T('Sensible')));
    mode.value = echo.searchMode;
    const parts = [el('h3', null, T('Suggestions')),
      el('div', { class: 'bar' }, el('button', { type: 'button', disabled: !!echo.search, onclick: targetsSearch }, T('Chercher des objets')), mode,
        el('span', null, T('Aide au repérage : des objets peuvent manquer.'))),
      el('p', { id: 'targetState', class: echo.searchMsg ? 'errors' : 'muted' }, echo.searchMsg)];
    if (list.length) {
      const may = canCommand();
      parts.push(el('table', null, el('tr', null, [T('Heure'), T('Bord et distance'), T('Journal'), ''].map((h) => el('th', null, h))),
        list.map((t) => {
          const i = echo.infos.get(t.log), e = echoEntry(t.log);
          return el('tr', t.key === echo.selected ? { class: 'sel' } : null,
            el('td', null, i ? echoTimeText(EV.toAxis(i, t.t_log_us)) : '—'),
            el('td', null, (t.slant_m < 0 ? T('bâbord') : T('tribord')) + ' · ' + numFmt(t.ground_m, 1) + ' m'),
            el('td', null, (e ? e.file : t.log) + (t.simulated ? ' · ' + T('SIMULATION') : '')),
            el('td', null, el('button', { type: 'button', onclick: () => contactSee(t) }, T('Voir')), ' ',
              el('button', { type: 'button', disabled: !may || !i, onclick: () => targetKeep(t) }, T('Garder…')), ' ',
              el('button', { type: 'button', disabled: !may, onclick: () => targetDrop(t) }, T('Écarter'))));
        })));
    } else if (echo.searched && !echo.search && !echo.searchMsg) {
      parts.push(el('p', { class: 'muted' }, T('Aucune suggestion.')));
    }
    box.replaceChildren(...parts);
  }
  function targetKeep(t) {
    const info = echo.infos.get(t.log), ch = info && info.channels.find((c) => c.channel === t.channel);
    if (!ch) return;
    contactSee(t);
    contactDialog({ band: { id: t.log, info, ch }, t: t.t_log_us, y: EV.slantToY(ch, t.slant_m),
                    shadow: { start: EV.slantToY(ch, t.shadow_start_m), end: EV.slantToY(ch, t.shadow_end_m) } }, null);
  }
  function targetDrop(t) {
    call('target_dismiss', { session: t.session, log: t.log, t0_us: t.t0_us, t1_us: t.t1_us, slant_m: t.slant_m }).then((r) => {
      if (r.type !== 'target_dismiss') { showCmdError(r); return; }
      echo.targets = echo.targets.filter((x) => x !== t);
      targetsRender();
      echoDraw(false);
    });
  }

  // ---------------------------------------------------------------- classes de fond (T19i, A-VALIDER Q73)
  // Calcul dans HydroBridge sur les journaux relus cochés ; noms donnés ici, montrés par BathyView et dans les exports.
  const seabed = { session: '', st: null, classes: 4, msg: '', timer: 0 };
  function seabedLogs() { return echo.checked.filter((id) => !id.startsWith(ECHO_LIVE_IDS) && echo.infos.has(id)); }
  function seabedTake(r) {
    if (r.type === 'error') { seabed.msg = r.message || ''; seabedRender(); return; }
    if (r.session !== echo.session) return;
    if (!seabed.st && r.layers.length) seabed.classes = r.classes;
    seabed.st = r;
    seabed.msg = r.error;
    clearTimeout(seabed.timer);
    if (r.running) seabed.timer = setTimeout(seabedLoad, 500);
    seabedRender();
  }
  function seabedLoad() {
    if (!echo.session || !connected) return;
    if (seabed.session !== echo.session) { seabed.session = echo.session; seabed.st = null; seabed.msg = ''; }
    call('seabed_state', { session: echo.session }).then(seabedTake);
  }
  function seabedRun() {
    seabed.msg = '';
    call('seabed_run', { session: echo.session, logs: seabedLogs(), classes: seabed.classes }).then(seabedTake);
  }
  function seabedRename(layer, inputs) {
    call('seabed_rename', { session: echo.session, layer: layer.id, names: inputs.map((i) => i.value) }).then(seabedTake);
  }
  function seabedWarning(w) {
    if (w.code === 'uniform') return T('Classes très proches : le fond est peut-être uniforme');
    if (w.code === 'depths') return T('Profondeur très variable : classes moins sûres');
    if (w.code === 'deep') return T('Classes moins sûres en eau profonde');
    return F(T("Niveau changé d'un coup à {0} : réglage de l'écran ?"), utcFmt(w.t_us).slice(-8, -3) + ' UTC');
  }
  function seabedTexture(k) {
    return k === 'smooth' ? T('lisse') : k === 'medium' ? T('moyenne', 'texture') : k === 'strong' ? T('marquée') : '—';
  }
  function seabedRender() {
    const box = $('seabedBox');
    if (!box) return;
    if (box.contains(document.activeElement) && document.activeElement.type === 'text') return;  // nom en cours de saisie
    const logs = seabedLogs(), st = seabed.st, layers = st ? st.layers : [], may = canCommand(), busy = !!st && st.running;
    if (!logs.length && !layers.length) { box.replaceChildren(); return; }
    const count = el('select', { disabled: busy || !may, onchange: () => {
      seabed.classes = Number(count.value);
      if (layers.length && logs.length) seabedRun();
    } }, [2, 3, 4, 5, 6].map((n) => el('option', { value: String(n) }, String(n))));
    count.value = String(seabed.classes);
    const parts = [el('h3', null, T('Nature du fond'), st && st.simulated ? el('b', { class: 'warn' }, ' ' + T('SIMULATION')) : null),
      el('div', { class: 'bar' }, el('button', { type: 'button', disabled: busy || !may || !logs.length, onclick: seabedRun }, T('Classer les fonds…')),
        lbl(T('Nombre de classes') + ' ', count))];
    if (busy) parts.push(el('p', { class: 'muted', role: 'status' }, F(T('Calcul en cours : {0} %'), numFmt(st.percent))));
    if (seabed.msg && !busy) parts.push(el('p', { class: 'errors' }, seabed.msg));
    if (st && !busy) {
      for (const s of st.skipped)
        parts.push(el('p', { class: 'warn' }, s.log + ' : ' + (s.code === 'coarse'
          ? F(T('Échantillons trop espacés ({0} cm) pour classer le fond'), numFmt(s.sample_m * 100, 1)) : s.text)));
      if (layers.length > 1) parts.push(el('p', { class: 'warn' }, T('Classes non comparables : appareil ou portée différents')));
      for (const l of layers) {
        parts.push(el('h4', null, l.label + ' · ' + l.log_files.join(', ')));
        for (const w of l.warnings) parts.push(el('p', { class: 'warn' }, seabedWarning(w) + (w.log ? ' (' + w.log + ')' : '')));
        const inputs = l.classes.map((c, k) => el('input', { type: 'text', list: 'seabedNames', maxlength: '40', disabled: !may,
          value: c.name, placeholder: F(T('Classe {0}'), k + 1), 'aria-label': F(T('Classe {0}'), k + 1),
          onchange: () => seabedRename(l, inputs) }));
        parts.push(el('table', { class: 'seabed' }, el('tr', null, ['', T('Nom'), T('Écho (dB)'), T('Texture'), T('Surface (m²)')].map((h) => el('th',
            h === T('Texture') ? { title: T('Par rapport aux autres classes de ce tableau') } : null, h))),
          l.classes.map((c, k) => el('tr', null, el('td', null, swatch(c.color)), el('td', null, inputs[k]),
            el('td', null, numFmt(c.level_db, 1)), el('td', null, seabedTexture(c.texture)), el('td', null, numFmt(c.area_m2)))),
          el('tr', null, el('td', null, swatch('#B4B4B4')), el('td', { colspan: '4' },
            F(T('{0} % de mailles indéterminées'), numFmt(l.undetermined * 100))))));
      }
      if (layers.length)
        parts.push(el('datalist', { id: 'seabedNames' }, [T('vase'), T('sable'), T('gravier'), T('roche'), T('herbier'), T('autre')]
          .map((n) => el('option', { value: n }))));
    }
    parts.push(el('p', { class: 'caution' }, T("Classes d'écho, non vérifiées : ce n'est pas une nature de fond. À confirmer par un prélèvement ou une image.")));
    box.replaceChildren(...parts);
  }
  function swatch(color) {
    const s = el('span', { class: 'swatch' });
    s.style.background = color;
    return s;
  }

  // ---------------------------------------------------------------- contact demandé depuis la carte (T19k, Q72 a à c)
  // Une seule page appairée : sa fenêtre s'ouvre ; plusieurs : bandeau « Ouvrir / Ignorer », la première l'emporte.
  let mapReq = '';    // demande montrée dans le bandeau
  let mapAsked = '';  // demande de l'adresse, à ouvrir une fois la page connectée et appairée
  function mapEnd() { mapReq = ''; $('mapBanner').hidden = true; }
  function mapRequest(m) {
    if (m.pages === 1 && !document.querySelector('dialog[open]')) { mapEnd(); mapTake(m.id); return; }
    mapReq = m.id;
    $('mapBanner').hidden = false;
  }
  $('mapOpen').addEventListener('click', () => { const id = mapReq; mapEnd(); mapTake(id); });
  $('mapIgnore').addEventListener('click', mapEnd);
  function mapTake(id) {
    call('contact_request_take', { id }).then((r) => {
      if (r.type !== 'contact_request_take') { showCmdError(r); return; }
      passShow({ session: r.session, list: r.passes, k: 0, keep: null });
    });
  }
  // Passage `x.k` montré dans l'échogramme, puis sa fenêtre « Contact ici » (passOpen)
  function passShow(x) {
    const p = x.list[x.k];
    echo.mapCursor = { origin: 'map', session: x.session, log: p.log, t_log_us: p.t_log_us, chan: p.chan, pass: x };
    if (tab !== 'echogram') showTab('echogram'); else echoShared(echo.mapCursor);
  }
  function passOpen(x) {
    const p = x.list[x.k], info = echo.infos.get(p.log), ch = info && info.channels.find((c) => c.channel === p.channel);
    if (ch) contactDialog({ band: { id: p.log, info, ch }, t: p.t_log_us, y: p.y_m, passes: x }, null);
  }

  let menuEl = null;
  function menuClose() { if (menuEl) { menuEl.remove(); menuEl = null; } }
  document.addEventListener('pointerdown', (e) => { if (menuEl && !menuEl.contains(e.target)) menuClose(); }, true);
  window.addEventListener('keydown', (e) => { if (e.key === 'Escape') menuClose(); });
  window.addEventListener('scroll', menuClose, true);
  function contactMenu(band, cx, cy) {
    menuClose();
    if (!echo.view) return;
    const cv = band.cv, r = cv.getBoundingClientRect(), k = cv.width / Math.max(1, r.width);
    const fx = (cx - r.left) / r.width, fy = (cy - r.top) / r.height;
    const t = echo.view.t0 + fx * (echo.view.t1 - echo.view.t0), d = echoDepth(band), y = d.top + fy * (d.bottom - d.top);
    const may = canCommand(), items = [];
    const item = (text, f, off) => el('button', { type: 'button', disabled: off, onclick: () => { menuClose(); f(); } }, text);
    const on = EV.hit(contactMarks(band, cv.width, cv.height), (cx - r.left) * k, (cy - r.top) * k, 16 * k);
    if (on) {
      items.push(item(T('Modifier le contact…'), () => contactDialog(null, on.c), !may));
      items.push(item(T('Supprimer le contact…'), () => contactDelete(on.c), !may));
    } else if (EV.isSide(band.ch.chan)) {
      items.push(item(T('Contact ici…'), () => contactDialog({ band, t: Math.round(EV.toLog(band.info, t)), y }, null), !may));
    }
    if (EV.isSide(band.ch.chan) && !may)
      items.push(el('p', { class: 'muted' }, T('Appairer cet appareil pour ajouter un contact')));
    items.push(item(T('Curseur ici'), () => echoCursor(band, t)));
    menuEl = el('div', { class: 'menu' }, items);
    document.body.append(menuEl);
    menuEl.style.left = Math.max(4, Math.min(cx, window.innerWidth - menuEl.offsetWidth - 4)) + 'px';
    menuEl.style.top = Math.max(4, Math.min(cy, window.innerHeight - menuEl.offsetHeight - 4)) + 'px';
  }

  // Fenêtre « Contact ici » (`at` : bande, heure du journal, ordonnée) ou « Modifier le contact » (`old`)
  function contactDialog(at, old) {
    if (echo.dlg) return;
    let band = at ? at.band : null;
    if (old && contactEntry(old)) {  // loupe d'un contact existant : si son journal est lu
      const info = echo.infos.get(old.log);
      const ch = info && info.channels.find((c) => c.channel === old.channel);
      if (ch) band = { id: old.log, info, ch };
    }
    const session = echo.session;
    const p = { t: old ? old.t_log_us : at.t, y: old ? (band ? EV.slantToY(band.ch, old.slant_m) : 0) : at.y };
    let m = at && at.shadow ? at.shadow : { start: null, end: null }, data = null, busy = false, again = false, gone = false;
    let img = null, imgView = null, lp = null, lp0 = null, fetchTimer = null, want = '';
    // mode des clics dans la loupe (Q70 b) : « shadow » (traits de l'ombre) ou « outline » (contour de l'objet)
    let mode = 'shadow', verts = [], closed = false, outlineTouched = false, autoSize = null;
    if (old && band && old.shadow_start_m !== null)
      m = { start: EV.slantToY(band.ch, old.shadow_start_m), end: EV.slantToY(band.ch, old.shadow_end_m) };
    if (old && old.outline && old.outline.length >= 3) {
      verts = old.outline.map((v) => ({ t: v[0], y: v[1] }));
      closed = true;
    }
    const cv = el('canvas', { class: 'loupe', width: '640', height: '400' });
    const facts = el('div'), shadow = el('p', { class: 'shadow' }), outl = el('p', { class: 'shadow' });
    const msg = el('p', { class: 'errors' }), help = el('p', { class: 'muted help' });
    const kind = el('select', null, ['wreck', 'rock', 'structure', 'other'].map((k) => el('option', { value: k }, kindName(k))));
    const kept = at && at.passes ? at.passes.keep : null;  // champs déjà saisis sur un autre passage
    kind.value = old ? old.kind : kept ? kept.kind : 'other';
    const name = el('input', { maxlength: '80', value: old ? old.label : kept ? kept.name : '', placeholder: T('Contact 1, Contact 2…') });
    const note = el('textarea', { rows: '2', maxlength: '1000' });
    note.value = old ? old.note : kept ? kept.note : '';
    const len = el('input', { class: 'n', inputmode: 'decimal', value: old && old.length_m !== null ? fieldFmt(old.length_m) : '' });
    const wid = el('input', { class: 'n', inputmode: 'decimal', value: old && old.width_m !== null ? fieldFmt(old.width_m) : '' });
    if (old && old.outline_length_m !== undefined && old.length_m !== null && old.width_m !== null &&
        fieldFmt(old.length_m) === fieldFmt(old.outline_length_m) && fieldFmt(old.width_m) === fieldFmt(old.outline_width_m))
      autoSize = { len: len.value, wid: wid.value };  // champs repris du contour : suivent le contour
    const clear = el('button', { type: 'button', onclick: () => {
      if (mode === 'shadow') m = { start: null, end: null };
      else { verts = []; closed = false; outlineTouched = true; }
      paint();
      measure();
    } });
    const modeShadow = el('button', { type: 'button', onclick: () => setMode('shadow') }, T('Ombre'));
    const modeOutline = el('button', { type: 'button', onclick: () => setMode('outline') }, T('Contour'));
    const zoomBtn = (text, title, k) => el('button', { type: 'button', title, onclick: () => setView(EV.loupeZoom(lp, k, 0.5, 0.5, band.ch, p.t, false)) }, text);
    const ok = el('button', { type: 'button', class: 'primary', disabled: true, onclick: save1 }, T('Enregistrer'));
    let next = null;
    const ps = at && at.passes, nPass = ps ? ps.list.length : 0;
    const other = nPass > 1 ? el('button', { type: 'button', onclick: () => {
      next = { session: ps.session, list: ps.list, k: (ps.k + 1) % nPass, keep: { kind: kind.value, name: name.value, note: note.value } };
      dlg.close();
    } }, F(T('Autre passage ({0} sur {1})'), (ps.k + 1) % nPass + 1, nPass)) : null;
    const dlg = el('dialog', { class: 'contact' },
      el('h2', null, old ? T('Modifier le contact') : T('Contact ici')), other ? el('div', { class: 'bar' }, other) : null, facts,
      band ? [el('div', { class: 'bar tools' }, el('span', { class: 'seg' }, modeShadow, modeOutline), el('span', { class: 'grow' }),
                zoomBtn('−', T('Zoom arrière'), 2), zoomBtn('+', T('Zoom avant'), 0.5),
                el('button', { type: 'button', onclick: () => setView(lp0) }, T('Vue de départ'))),
        cv, help, el('div', { class: 'bar' }, shadow, outl, clear)]
        : el('p', { class: 'muted' }, T('Loupe absente : journal non coché ou introuvable.')),
      old ? (old.thumb ? el('img', { class: 'thumb', alt: T('Vignette'), src: 'contact.png?' + new URLSearchParams({ session: old.session, id: old.id, s: old.seq }).toString() })
        : el('p', { class: 'muted' }, T('pas de vignette (mosaïque absente)'))) : null,
      el('div', { class: 'fields' }, lbl(T('Type'), kind), lbl(T('Nom'), name), lbl(T('Longueur (m)'), len), lbl(T('Largeur (m)'), wid)),
      el('label', { class: 'note' }, T('Note'), note), msg,
      el('div', { class: 'actions' }, el('button', { type: 'button', onclick: () => dlg.close() }, T('Annuler')), ok));
    dlg.addEventListener('close', () => { gone = true; echo.dlg = null; clearTimeout(fetchTimer); if (img) img.close(); dlg.remove(); if (next) passShow(next); });
    echo.dlg = dlg;  // en direct, la vue n'avance plus tant que la fenêtre est ouverte
    document.body.append(dlg);
    dlg.showModal();

    function setMode(x) {
      mode = x;
      modeShadow.classList.toggle('on', x === 'shadow');
      modeOutline.classList.toggle('on', x === 'outline');
      clear.textContent = x === 'shadow' ? T("Effacer l'ombre") : T('Effacer le contour');
      help.textContent = x === 'shadow'
        ? T("Ombre : cliquer au début puis à la fin de l'ombre ; glisser un trait pour le déplacer.")
        : T("Contour : cliquer autour de l'écho de l'objet, puis sur le premier sommet (ou double-clic) pour fermer ; glisser un sommet pour le déplacer.");
      if (at && at.shadow && x === 'shadow') help.prepend(T("Traits placés par la recherche : à vérifier."), ' ');
      help.append(' ', T('Molette : zoom (Maj : profondeur seule) ; glisser ailleurs : déplacer la vue.'));
      paint();
    }
    function request() {
      const has = band && m.start !== null && m.end !== null;
      const q = { shadow_start_m: has ? EV.yToSlant(band.ch, m.start) : null, shadow_end_m: has ? EV.yToSlant(band.ch, m.end) : null };
      if (band && (outlineTouched || !old)) q.outline = closed ? verts.map((v) => [Math.round(v.t), v.y]) : null;
      if (old) {
        if (!band) { q.shadow_start_m = old.shadow_start_m; q.shadow_end_m = old.shadow_end_m; }  // sans loupe : mesure gardée
        return Object.assign(q, { session: old.session, id: old.id });
      }
      return Object.assign(q, { session, log: band.id, channel: band.ch.channel, t_us: p.t, y_m: p.y });
    }
    // mesure par le service, une demande à la fois (la dernière position des traits l'emporte)
    function measure() {
      if (busy) { again = true; return; }
      busy = true;
      call('contact_measure', request()).then((r) => {
        busy = false;
        if (gone) return;
        if (r.type !== 'contact_measure') {
          msg.textContent = r.message || '';
          ok.disabled = true;
          if (r.code === 'pending') setTimeout(() => { if (!gone) measure(); }, 1000);  // navigation en lecture
          return;
        }
        msg.textContent = '';
        ok.disabled = false;
        data = r;
        show();
        if (again) { again = false; measure(); }
      });
    }
    function show() {
      const r = data;
      const rows = [[T('Heure'), utcFmt(r.t_us, true) + (r.log_position ? ' ' + T('(heure du journal)') : ' UTC')],
        [r.outline ? T('Position (centre du contour)') : T('Position'), posText(r.lat, r.lon) + (r.log_position ? ' · ' + T('position du journal') : '')],
        [T('Bord et distance'), (r.slant_m < 0 ? T('bâbord') : T('tribord')) + ' · ' + numFmt(r.ground_m, 1) + ' m'],
        [T('Hauteur du sonar au-dessus du fond'), r.altitude_m === null ? T('fond non trouvé') : numFmt(r.altitude_m, 1) + ' m']];
      facts.replaceChildren(kv(rows), r.simulated ? el('p', { class: 'simtag' }, T('SIMULATION')) : '');
      if (r.shadow_m === null) shadow.textContent = T('ombre non mesurée');
      else if (r.height_m === null) shadow.textContent = F(T('Ombre {0} m'), numFmt(r.shadow_m, 1)) + ' · ' + T('hauteur impossible : fond non trouvé');
      else shadow.textContent = F(T('Ombre {0} m → hauteur ≈ {1} m'), numFmt(r.shadow_m, 1), numFmt(r.height_m, 1));
      if (!r.outline) { outl.textContent = closed ? '' : T('contour non tracé'); return; }
      outl.textContent = F(T('Contour {0} × {1} m (≈ {2} m²)'), numFmt(r.outline.length_m, 1), numFmt(r.outline.width_m, 1), numFmt(r.outline.area_m2, 0));
      // longueur et largeur reprises du contour, sauf si elles ont été saisies à la main
      const free = (f, k) => f.value.trim() === '' || (autoSize && f.value === autoSize[k]);
      if (outlineTouched && free(len, 'len') && free(wid, 'wid')) {
        len.value = fieldFmt(Math.round(r.outline.length_m * 10) / 10);
        wid.value = fieldFmt(Math.round(r.outline.width_m * 10) / 10);
        autoSize = { len: len.value, wid: wid.value };
      }
    }
    function save1() {
      const a = EV.parseSize(len.value), b = EV.parseSize(wid.value);
      if (Number.isNaN(a) || Number.isNaN(b)) { msg.textContent = T('Longueur ou largeur invalide (en mètres, 1000 au plus)'); return; }
      if (band && mode === 'outline' && !closed && verts.length) { msg.textContent = T("Contour non fermé : le fermer ou l'effacer"); return; }
      ok.disabled = true;
      call('contact_save', Object.assign(request(), { kind: kind.value, label: name.value, note: note.value, length_m: a, width_m: b })).then((r) => {
        if (gone) return;
        if (r.type !== 'contact_save') { msg.textContent = r.message || ''; ok.disabled = false; return; }
        echo.selected = r.contact.id;
        dlg.close();
        contactsLoad();
      });
    }
    // ------------------------------------------------ loupe : vue, image, dessin
    const X = (t) => (t - lp.t0) / (lp.t1 - lp.t0) * cv.width, Y = (y) => (y - lp.top) / (lp.bottom - lp.top) * cv.height;
    const ptOf = (e) => {  // pixels du canevas
      const r = cv.getBoundingClientRect();
      return { x: (e.clientX - r.left) / r.width * cv.width, y: (e.clientY - r.top) / r.height * cv.height };
    };
    const tOf = (x) => lp.t0 + x / cv.width * (lp.t1 - lp.t0), yOf = (y) => lp.top + y / cv.height * (lp.bottom - lp.top);
    const vertsPx = () => verts.map((v) => ({ x: X(v.t), y: Y(v.y) }));
    function setView(v) {
      lp = v;
      paint();
      clearTimeout(fetchTimer);
      fetchTimer = setTimeout(fetchImage, 150);
    }
    function fetchImage() {
      const pal = document.documentElement.dataset.theme === 'night' ? 'night' : echo.pal;
      const view = lp;
      const q = { session, log: band.id, ch: band.ch.channel, t0: view.t0, t1: view.t1, w: cv.width, h: cv.height, top: view.top, bottom: view.bottom, pal, lines: 0 };
      const url = 'echogram.png?' + new URLSearchParams(q).toString();
      if (url === want) return;
      want = url;
      fetch(url, { cache: 'no-store' }).then((r) => {
        if (!r.ok) throw new Error(String(r.status));
        return r.blob();
      }).then((x) => createImageBitmap(x)).then((x) => {
        if (gone || want !== url) { x.close(); return; }
        if (img) img.close();
        img = x;
        imgView = view;
        paint();
      }).catch(() => { if (want === url) want = ''; });
    }
    function paint() {
      if (!band || !lp) return;
      const ctx = cv.getContext('2d'), W = cv.width, H = cv.height;
      ctx.fillStyle = '#000';
      ctx.fillRect(0, 0, W, H);
      if (img && imgView) {  // dernière image reçue, placée à son heure et à sa profondeur (aperçu pendant un geste)
        ctx.imageSmoothingEnabled = false;
        ctx.drawImage(img, X(imgView.t0), Y(imgView.top), X(imgView.t1) - X(imgView.t0), Y(imgView.bottom) - Y(imgView.top));
      }
      const Xp = X(p.t);
      const night = document.documentElement.dataset.theme === 'night', c1 = night ? '#c0331f' : '#4fc3f7', c2 = night ? '#c0661c' : '#ff9d2e';
      const c3 = night ? '#e05a3a' : '#7CFC00';
      if (m.start !== null && m.end !== null) {
        ctx.fillStyle = 'rgba(160,160,160,.45)';
        const a = Y(m.start), b = Y(m.end);
        ctx.fillRect(Xp - 10, Math.min(a, b), 20, Math.abs(b - a));
      }
      ctx.strokeStyle = c2;
      ctx.lineWidth = 1;
      ctx.setLineDash([4, 4]);
      ctx.beginPath(); ctx.moveTo(Xp, 0); ctx.lineTo(Xp, H); ctx.stroke();
      ctx.setLineDash([]);
      ctx.lineWidth = 2;
      ctx.beginPath(); ctx.arc(Xp, Y(p.y), 7, 0, 2 * Math.PI); ctx.stroke();
      ctx.font = '13px system-ui, sans-serif';
      ctx.globalAlpha = mode === 'shadow' ? 1 : 0.5;
      for (const [v, text] of [[m.start, T("début de l'ombre")], [m.end, T("fin de l'ombre")]]) {
        if (v === null) continue;
        ctx.strokeStyle = c1;
        ctx.beginPath(); ctx.moveTo(Xp - 60, Y(v)); ctx.lineTo(Xp + 60, Y(v)); ctx.stroke();
        ctx.lineWidth = 3;
        ctx.strokeStyle = '#000';
        ctx.textBaseline = 'middle';
        ctx.strokeText(text, Xp + 66, Y(v));
        ctx.fillStyle = c1;
        ctx.fillText(text, Xp + 66, Y(v));
        ctx.lineWidth = 2;
      }
      // contour : trait, sommets (le premier plus gros tant qu'il n'est pas fermé)
      ctx.globalAlpha = mode === 'outline' ? 1 : 0.5;
      const px = vertsPx();
      if (px.length) {
        ctx.strokeStyle = c3;
        ctx.lineWidth = 2;
        ctx.beginPath();
        px.forEach((q, k) => (k ? ctx.lineTo(q.x, q.y) : ctx.moveTo(q.x, q.y)));
        if (closed) ctx.closePath();
        ctx.stroke();
        if (closed) { ctx.fillStyle = 'rgba(124,252,0,.12)'; ctx.fill(); }
        ctx.fillStyle = c3;
        px.forEach((q, k) => { ctx.beginPath(); ctx.arc(q.x, q.y, k === 0 && !closed ? 6 : 4, 0, 2 * Math.PI); ctx.fill(); });
      }
      ctx.globalAlpha = 1;
    }
    if (band) {
      lp0 = EV.loupe(band.ch, p.t, p.y);
      lp = lp0;
      // gestes : clic sans glisser = poser (trait ou sommet) ; glisser un trait ou un sommet = le déplacer ; glisser
      // ailleurs = déplacer la vue ; molette = zoom ; deux doigts = zoom et déplacement
      const pts = new Map();
      let g = null, two = null;
      const tol = () => 10 * cv.width / Math.max(1, cv.getBoundingClientRect().width);
      cv.addEventListener('pointerdown', (e) => {
        if (e.pointerType === 'mouse' && e.button !== 0) return;
        cv.setPointerCapture(e.pointerId);
        const q = ptOf(e);
        pts.set(e.pointerId, q);
        if (pts.size === 2) {
          const [a, b] = [...pts.values()];
          two = { a0: a, b0: b, view: lp };
          g = null;
          return;
        }
        if (pts.size > 2) return;
        let what = 'pan', k = -1;
        if (mode === 'outline') {
          k = EV.vertexAt(vertsPx(), q.x, q.y, tol());
          if (k >= 0 && !(k === 0 && !closed && verts.length >= 3)) what = 'vertex';
        } else {
          const near = [m.start, m.end].map((v) => (v === null ? Infinity : Math.abs(Y(v) - q.y)));
          if (Math.min(...near) <= tol() && Math.abs(q.x - X(p.t)) <= 80) { what = 'line'; k = near[0] <= near[1] ? 0 : 1; }
        }
        g = { what, k, x: q.x, y: q.y, view: lp, moved: false };
      });
      cv.addEventListener('pointermove', (e) => {
        if (!pts.has(e.pointerId)) return;
        const q = ptOf(e);
        pts.set(e.pointerId, q);
        if (two && pts.size === 2) {
          const [a, b] = [...pts.values()], v = two.view;
          const d0 = Math.max(10, Math.hypot(two.a0.x - two.b0.x, two.a0.y - two.b0.y)), d1 = Math.max(10, Math.hypot(a.x - b.x, a.y - b.y));
          const m0 = { x: (two.a0.x + two.b0.x) / 2, y: (two.a0.y + two.b0.y) / 2 }, m1 = { x: (a.x + b.x) / 2, y: (a.y + b.y) / 2 };
          const z = EV.loupeZoom(v, d0 / d1, m0.x / cv.width, m0.y / cv.height, band.ch, p.t, false);
          setView(EV.loupePan(z, -(m1.x - m0.x) / cv.width * (z.t1 - z.t0), -(m1.y - m0.y) / cv.height * (z.bottom - z.top), band.ch, p.t));
          return;
        }
        if (!g) return;
        if (!g.moved && Math.hypot(q.x - g.x, q.y - g.y) > (e.pointerType === 'mouse' ? 4 : 8)) g.moved = true;
        if (!g.moved) return;
        if (g.what === 'pan') {
          const v = g.view;
          setView(EV.loupePan(v, -(q.x - g.x) / cv.width * (v.t1 - v.t0), -(q.y - g.y) / cv.height * (v.bottom - v.top), band.ch, p.t));
        } else if (g.what === 'line') {
          const r = EV.placeShadow(m, Math.max(lp.top, Math.min(lp.bottom, yOf(q.y))), p.y, g.k === 0 ? 'start' : 'end');
          m = { start: r.start, end: r.end };
          paint();
          measure();
        } else {
          verts[g.k] = { t: tOf(q.x), y: Math.max(lp.top, Math.min(lp.bottom, yOf(q.y))) };
          outlineTouched = true;
          paint();
          if (closed) measure();
        }
      });
      const end = (e) => {
        if (!pts.has(e.pointerId)) return;
        pts.delete(e.pointerId);
        if (two) { if (!pts.size) two = null; return; }
        const x = g;
        g = null;
        if (!x || x.moved || e.type === 'pointercancel') return;
        if (mode === 'shadow') {  // clic : trait posé (le plus proche s'il y en a deux)
          const r = EV.placeShadow(m, Math.max(lp.top, Math.min(lp.bottom, yOf(x.y))), p.y, null);
          m = { start: r.start, end: r.end };
          paint();
          if (m.start !== null && m.end !== null) measure();
          return;
        }
        const act = EV.outlineClick(vertsPx(), closed, x.x, x.y, tol());
        if (act === 'close') closed = true;
        else if (act === 'add') verts.push({ t: tOf(x.x), y: yOf(x.y) });
        else return;
        outlineTouched = true;
        paint();
        if (closed) measure();
      };
      cv.addEventListener('pointerup', end);
      cv.addEventListener('pointercancel', end);
      cv.addEventListener('dblclick', (e) => {  // double-clic : contour fermé sur le dernier sommet utile
        if (mode !== 'outline' || closed) return;
        e.preventDefault();
        verts.length = EV.trimDouble(vertsPx(), tol());
        if (verts.length >= 3) { closed = true; outlineTouched = true; measure(); }
        paint();
      });
      cv.addEventListener('wheel', (e) => {
        e.preventDefault();
        const q = ptOf(e);
        setView(EV.loupeZoom(lp, e.deltaY > 0 ? 1.25 : 0.8, q.x / cv.width, q.y / cv.height, band.ch, p.t, e.shiftKey));
      }, { passive: false });
      setMode(verts.length ? 'outline' : 'shadow');
      fetchImage();  // image figée, même en direct (refaite après un zoom ou un déplacement)
    }
    measure();
  }


  // Barre de temps des journaux montrés : fenêtre visible (glisser), clic = centrer
  function echoTimeBar(tb) {
    let drag = null;
    const tAt = (e) => {
      const r = tb.getBoundingClientRect(), ext = EV.extent(echoShown());
      return ext.t0 + (e.clientX - r.left) / r.width * (ext.t1 - ext.t0);
    };
    tb.addEventListener('pointerdown', (e) => {
      if (!echo.view || !EV.extent(echoShown())) return;
      tb.setPointerCapture(e.pointerId);
      const t = tAt(e);
      const span = echo.view.t1 - echo.view.t0;
      if (t < echo.view.t0 || t > echo.view.t1) { echo.view = { t0: t - span / 2, t1: t + span / 2 }; echoDraw(false); }
      drag = { t, view: echo.view };
    });
    tb.addEventListener('pointermove', (e) => {
      if (!drag) return;
      const dt = tAt(e) - drag.t;
      echo.view = { t0: drag.view.t0 + dt, t1: drag.view.t1 + dt };
      echoDraw(false);
    });
    const end = () => { drag = null; };
    tb.addEventListener('pointerup', end);
    tb.addEventListener('pointercancel', end);
    echo.timeBar = tb;
  }
  function echoTimeBarDraw() {
    const tb = echo.timeBar;
    const ext = EV.extent(echoShown());
    if (!tb || !ext || !echo.view || !tb.isConnected) return;
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const W = Math.max(50, Math.round(tb.clientWidth * dpr)), H = Math.round(40 * dpr);
    if (tb.width !== W || tb.height !== H) { tb.width = W; tb.height = H; }
    const ctx = tb.getContext('2d');
    const cs = getComputedStyle(document.documentElement);
    const full = Math.max(1, ext.t1 - ext.t0);
    ctx.fillStyle = cs.getPropertyValue('--line') || '#888';
    ctx.fillRect(0, 0, W, H);
    const x0 = (echo.view.t0 - ext.t0) / full * W, x1 = (echo.view.t1 - ext.t0) / full * W;
    ctx.fillStyle = cs.getPropertyValue('--accent') || '#06c';
    ctx.globalAlpha = 0.6;
    ctx.fillRect(x0, 0, Math.max(2 * dpr, x1 - x0), H);
    ctx.globalAlpha = 1;
    ctx.fillStyle = cs.getPropertyValue('--fg') || '#000';
    ctx.font = Math.round(12 * dpr) + 'px system-ui, sans-serif';
    ctx.textBaseline = 'middle';
    ctx.textAlign = 'left';
    ctx.fillText(echoTimeText(ext.t0), 4 * dpr, H / 2);
    ctx.textAlign = 'right';
    ctx.fillText(echoTimeText(ext.t1), W - 4 * dpr, H / 2);
    if (echo.cursor) ctx.fillRect(Math.round((echo.cursor.t - ext.t0) / full * W), 0, Math.max(1, dpr), H);
  }

  window.addEventListener('keydown', (e) => {
    if (tab !== 'echogram' || !echo.view || /^(INPUT|SELECT|TEXTAREA)$/.test((e.target || {}).tagName || '')) return;
    if (e.key === 'ArrowLeft') { echoShift(-1); e.preventDefault(); }
    else if (e.key === 'ArrowRight') { echoShift(1); e.preventDefault(); }
    else if (e.key === '+' || e.key === '=') { echoZoom(0.5, 0.5); e.preventDefault(); }
    else if (e.key === '-' || e.key === '_') { echoZoom(2, 0.5); e.preventDefault(); }
  });
  window.addEventListener('resize', () => { if (tab === 'echogram') echoDraw(false); });

  // ------------------------------------------------------------------ onglet Appareils
  function renderDevices() {
    const card = $('devicesCard');
    const parts = [];
    if (!who.authorized) {
      const v = { code: '', name: '' };
      parts.push(el('h2', null, T('Appairer')),
        lbl(T("Code d'appairage"), input(v, 'code', { cls: 'n' })),
        lbl(T('Nom de cet appareil'), input(v, 'name')),
        el('button', { type: 'button', class: 'primary', disabled: !connected, onclick: () => {
          call('pair', { code: v.code.trim(), name: v.name.trim() }).then((r) => {
            if (r.type === 'paired') { store(TOKEN_KEY, r.token); devMsg = null; refreshWho(); }
            else { devMsg = { ok: false, text: r.message || '' }; renderDevices(); }
          });
        } }, T('Appairer')),
        el('p', { class: 'muted' }, T("Le code est affiché dans la console de HydroBridge et écrit dans appairage-code.txt.")));
      // champs actifs même sans appairage (input() les grise sinon)
      for (const i of parts) if (i.querySelectorAll) for (const x of i.querySelectorAll('input')) x.disabled = !connected;
    } else {
      if (who.local) parts.push(el('p', null, T('Cette machine commande HydroBridge sans code.')));
      if (who.name) parts.push(el('p', null, F(T('Cet appareil : {0}'), who.name)));
      parts.push(el('h2', null, T('Appareils appairés')));
      for (const d of devices)
        parts.push(el('div', { class: 'row' },
          el('span', { class: 'grow' }, el('b', null, d.name), ' · ', F(T('ajouté le {0}'), dateFmt(d.added, true))),
          el('button', { type: 'button', class: 'danger', onclick: () => {
            if (d.id === who.device && !confirm(T("Révoquer cet appareil ? Il faudra le code pour l'appairer de nouveau."))) return;
            call('unpair', { device: d.id }).then((r) => {
              if (r.type !== 'unpair_ok') { devMsg = { ok: false, text: r.message || '' }; renderDevices(); return; }
              if (d.id === who.device) store(TOKEN_KEY, null);
              refreshWho();
            });
          } }, T('Révoquer'))));
      parts.push(el('div', { class: 'actions' }, el('button', { type: 'button', onclick: () => {
        call('new_code').then((r) => {
          devMsg = r.type === 'new_code_ok'
            ? { ok: true, text: F(T("Nouveau code : {0} (les appareils appairés le restent)"), r.code) }
            : { ok: false, text: r.message || '' };
          renderDevices();
        });
      } }, T("Nouveau code d'appairage"))));
    }
    if (devMsg) parts.push(el('p', { class: devMsg.ok ? 'okmsg' : 'errors' }, devMsg.text));
    card.replaceChildren(...parts);
  }

  function renderAll() {
    renderHeader();
    renderStatus();
    if (!dirty) renderSettings();
    renderDevices();
    echoRender();
    exportsRender();
    csbRender();
  }

  // mode nuit (A-VALIDER Q45 a) : rouge sur noir, retenu par ce navigateur ; un appui l'ouvre ou le quitte
  function setNight(on) {
    if (on) document.documentElement.dataset.theme = 'night';
    else delete document.documentElement.dataset.theme;
    $('nightBtn').setAttribute('aria-pressed', on ? 'true' : 'false');
    store(NIGHT_KEY, on ? '1' : null);
    echoDraw(true);  // échogramme : palette de nuit suivie
  }
  $('nightBtn').addEventListener('click', () => setNight(document.documentElement.dataset.theme !== 'night'));
  setNight(load(NIGHT_KEY) === '1');
  // langue de la page (A-VALIDER Q45 b)
  const langSel = $('langSel');
  for (const [code, name] of LANGS) langSel.append(el('option', { value: code }, name));
  langSel.value = wantedLang(null);
  langSel.addEventListener('change', () => {
    store(LANG_KEY, langSel.value);
    exp.msg = csb.msg = null;  // écrits dans l'ancienne langue
    applyLang(langSel.value);
    if (tab === 'exports') exportsOpen();  // raisons traduites par le service
  });
  loadLang(langSel.value);

  // onglet ouvert par l'adresse (#status, #echogram, #exports, #settings, #devices : favori sur la tablette)
  window.addEventListener('hashchange', () => showTab(location.hash.slice(1)));
  translateStatic();
  renderAll();
  if (location.hash) showTab(location.hash.slice(1));
  connect();
})();
