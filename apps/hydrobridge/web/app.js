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
             subscribe: ['status', 'state', 'config'] });
      const token = load(TOKEN_KEY);
      const after = () => {
        refreshWho();
        call('get_state').then((m) => { onState(m); applyLang(wantedLang(m.language)); });
        call('get_config').then(onConfig);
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
      if (who.authorized) call('devices').then((d) => { if (d.type === 'devices') { devices = d.devices; renderDevices(); } });
      renderAll();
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
    if (!['status', 'settings', 'devices'].includes(t)) t = 'status';
    tab = t;
    if (location.hash !== '#' + t) history.replaceState(null, '', '#' + t);
    for (const s of document.querySelectorAll('.view')) s.hidden = s.id !== t;
    renderHeader();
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
    const notFwd = st.sources.filter((x) => x.forwarded === false).map((x) => x.name);
    if (notFwd.length)
      f.append(el('p', { class: 'muted' }, F(T('Non renvoyées : {0} — OpenCPN lit lui-même la passerelle, le serveur Signal K ou le bus CAN'),
                                             notFwd.join(', '))));

    const l = $('cardLive');
    l.replaceChildren(el('h2', null, T('Direct (BathyView)')));
    const rows = [[T('Appareils connectés'), numFmt(st.live.clients)], [T('Sondes produites'), numFmt(st.live.soundings)]];
    for (const x of st.live.streams)
      rows.push([T('Flux'), x.sensor + ' ' + numFmt(x.rate_hz, 1) + ' ' + T('Hz') +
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
             actisense_ngt1: T('NMEA 2000 — Actisense NGT-1 (binaire)') }[f] || f;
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
  function isN2k(c) { return isCan(c) || (c.kind !== 'signalk' && !!c.format && c.format !== 'nmea0183'); }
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
           isN2k(c) ? ' · ' + formatText(c.format) : null),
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
    form.replaceChildren(...[g, conns, snd, att, fwd, raw, live, net, msg, actions].filter((x) => x));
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
      const format = select(fv, 'format', ['nmea0183', 'yd_raw', 'actisense_n2k_ascii', 'actisense_ngt1'].map(
        (f) => [f, formatText(f)]), () => {
        if (fv.format === 'nmea0183') delete c.format;
        else c.format = fv.format;
        if (isN2k(c)) {
          delete c.pashr;
          // pas de choix de phrases à renvoyer pour une connexion NMEA 2000
          model.forward.filters = model.forward.filters.filter((x) => x.connection !== c.name);
        }
        const proposed = { yd_raw: ['udp', 1457], actisense_n2k_ascii: ['tcp', 60002], actisense_ngt1: ['serial', 115200] };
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
      if (!isN2k(c) && !isSk(c))  // variante de $PASHR : NMEA 0183 seulement (Q36 b)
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
  }

  // mode nuit (A-VALIDER Q45 a) : rouge sur noir, retenu par ce navigateur ; un appui l'ouvre ou le quitte
  function setNight(on) {
    if (on) document.documentElement.dataset.theme = 'night';
    else delete document.documentElement.dataset.theme;
    $('nightBtn').setAttribute('aria-pressed', on ? 'true' : 'false');
    store(NIGHT_KEY, on ? '1' : null);
  }
  $('nightBtn').addEventListener('click', () => setNight(document.documentElement.dataset.theme !== 'night'));
  setNight(load(NIGHT_KEY) === '1');
  // langue de la page (A-VALIDER Q45 b)
  const langSel = $('langSel');
  for (const [code, name] of LANGS) langSel.append(el('option', { value: code }, name));
  langSel.value = wantedLang(null);
  langSel.addEventListener('change', () => { store(LANG_KEY, langSel.value); applyLang(langSel.value); });
  loadLang(langSel.value);

  // onglet ouvert par l'adresse (#status, #settings, #devices : favori sur la tablette)
  window.addEventListener('hashchange', () => showTab(location.hash.slice(1)));
  translateStatic();
  renderAll();
  if (location.hash) showTab(location.hash.slice(1));
  connect();
})();
