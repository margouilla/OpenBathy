// OpenBathy - HydroBridge : logique de l'échogramme de la page web (T19j, A-VALIDER Q62, Q65)
// Copyright (C) 2026 Marcaurelio Franzetti - SPDX-License-Identifier: GPL-2.0-or-later
//
// Calculs sans dessin ni réseau, essayés sous Node.js (tests/hydrobridge/test_echoview.js) :
//  - axe du temps commun à plusieurs journaux (heure GNSS ; journal daté non recalé : heure du journal ; journal sans
//    date : seul, heure relative) et passage heure de l'axe ↔ heure du journal (recalage linéaire du service) ;
//  - vue du temps : bornes, zoom autour d'un point, vue de départ, suivi du direct ;
//  - profondeur de chaque bande : zoom autour du pointeur, déplacement, bornes ;
//  - gestes à deux doigts (profondeur ou temps) et double appui ;
//  - contacts (T19e) : loupe, traits de l'ombre, contact sous le pointeur, champs saisis ;
//  - disposition gardée par le navigateur (ordre, hauteurs, voies cachées, zoom de profondeur, journaux cochés) :
//    lecture prudente (toute valeur fausse est ignorée), écriture.
// Aucun texte affiché ici (les textes sont dans app.js, traduits).
'use strict';

(function (root) {
  const LAYOUT_VERSION = 1;
  const H_MIN = 60, H_MAX = 1000;          // hauteur d'une bande (px, Q65 f)
  const LIVE_SPAN = 60e6;                  // vue de départ d'un sonar en direct (µs)
  const FIRST_SPAN = 300e6;                // vue de départ d'un journal (µs)
  const ORDER = [0, 1, 2, 5, 3, 4];        // voies : primaire, secondaire, DownScan, latéral, bâbord, tribord

  // ---------------------------------------------------------------- axe du temps
  // Sorte d'heure d'un journal : « gnss » (recalé ou en direct), « log » (daté, non recalé), « rel » (sans date)
  function axisKind(info) {
    if (info.gnss_t0_us !== null && info.gnss_t0_us !== undefined) return 'gnss';
    return info.date_known ? 'log' : 'rel';
  }
  // Sorte d'heure prévue d'un journal de la liste (avant sa lecture) : recalé, daté ou non
  function entryKind(e) {
    if (e.live || (e.alignment && e.alignment.hb_navigation)) return 'gnss';
    return e.start_utc ? 'log' : 'rel';
  }
  // Heure de l'axe d'une heure du journal (recalage linéaire entre les bouts donnés par le service)
  function toAxis(info, t) {
    if (axisKind(info) !== 'gnss') return t;
    const a0 = info.gnss_t0_us, a1 = info.gnss_t1_us, d = info.t1_us - info.t0_us;
    if (!(d > 0)) return a0 + (t - info.t0_us);
    return a0 + (t - info.t0_us) * (a1 - a0) / d;
  }
  function toLog(info, a) {
    if (axisKind(info) !== 'gnss') return a;
    const a0 = info.gnss_t0_us, a1 = info.gnss_t1_us, d = info.t1_us - info.t0_us;
    if (!(d > 0) || !(a1 - a0 > 0)) return info.t0_us + (a - a0);
    return info.t0_us + (a - a0) * d / (a1 - a0);
  }
  // Un journal sans date se montre seul (Q65 d) : `kinds` sorte de chaque journal coché
  function canAdd(kinds, kind) {
    if (!kinds.length) return true;
    return kind !== 'rel' && !kinds.includes('rel');
  }
  // Sorte de l'axe : « gnss » si un journal au moins est à l'heure GNSS, « log » si tous sont datés non recalés,
  // « rel » pour un journal sans date
  function axisOf(infos) {
    const k = infos.map(axisKind);
    if (k.includes('rel')) return 'rel';
    return k.includes('gnss') ? 'gnss' : 'log';
  }
  // Étendue des journaux sur l'axe { t0, t1 } ; null si aucun
  function extent(infos) {
    let t0 = Infinity, t1 = -Infinity;
    for (const i of infos) {
      if (!i.channels || !i.channels.length) continue;
      t0 = Math.min(t0, toAxis(i, i.t0_us));
      t1 = Math.max(t1, toAxis(i, i.t1_us));
    }
    return t0 <= t1 ? { t0, t1 } : null;
  }

  // ---------------------------------------------------------------- vue du temps
  // Plus petite largeur : 20 pings de la voie la plus lente et 1 s
  function minSpan(infos) {
    let ping = 0.05;
    for (const i of infos) for (const c of i.channels || []) ping = Math.max(ping, c.ping_s || 0);
    return Math.max(20 * ping * 1e6, 1e6);
  }
  // Vue bornée à l'étendue, largeur entre `min` et l'étendue (au moins 1 s) ; heures entières
  function clampView(v, ext, min) {
    const full = Math.max(ext.t1 - ext.t0, 1e6);
    const span = Math.min(Math.max(v.t1 - v.t0, min, 1e6), full);
    const t0 = Math.max(ext.t0, Math.min(v.t0, ext.t0 + full - span));
    return { t0: Math.round(t0), t1: Math.round(t0 + span) };
  }
  // facteur `k` sur la largeur, autour de la fraction `at` (0 : bord gauche, 1 : bord droit)
  function zoomTime(v, k, at) {
    const c = v.t0 + (v.t1 - v.t0) * at;
    return { t0: c - (c - v.t0) * k, t1: c + (v.t1 - c) * k };
  }
  // Vue de départ : 60 dernières secondes s'il y a un sonar en direct, sinon tout jusqu'à 5 min, sinon le début
  function initialView(ext, live) {
    if (live) return { t0: ext.t1 - LIVE_SPAN, t1: ext.t1 };
    return { t0: ext.t0, t1: Math.min(ext.t1, ext.t0 + FIRST_SPAN) };
  }
  // Direct : la vue suit le dernier ping tant que son bord droit est au bout (à 2 % de la largeur ou 1 s près)
  function atEnd(v, ext) {
    return v.t1 >= ext.t1 - Math.max((v.t1 - v.t0) * 0.02, 1e6);
  }
  function follow(v, ext) {
    const span = v.t1 - v.t0;
    return { t0: ext.t1 - span, t1: ext.t1 };
  }
  // La vue montre-t-elle une partie de l'étendue ?
  function overlaps(v, ext) { return v.t1 > ext.t0 && v.t0 < ext.t1; }

  // ---------------------------------------------------------------- profondeur d'une bande
  // Ordonnées de la voie entière (résumé du service) ; sondeur depuis 0 m au moins (comme le service)
  function fullRange(ch) {
    return { top: ch.chan <= 2 ? Math.min(0, ch.top_m) : ch.top_m, bottom: ch.bottom_m };
  }
  function minDepthSpan(full) { return Math.max(0.2, (full.bottom - full.top) * 0.002); }
  // Intervalle [top, bottom] de largeur au moins `min`, gardé dans `full` (sauf s'il est plus large)
  function clampDepth(r, full) {
    const fs = full.bottom - full.top, min = minDepthSpan(full);
    let span = Math.max(min, r.bottom - r.top);
    if (span >= fs) return { top: full.top, bottom: full.bottom };
    let top = Math.max(full.top, Math.min(r.top, full.bottom - span));
    return { top, bottom: top + span };
  }
  // Zoom de facteur `k` (< 1 : plus près) autour de la fraction `at` de la hauteur (0 : haut)
  function zoomDepth(r, k, at, full) {
    const c = r.top + (r.bottom - r.top) * at;
    return clampDepth({ top: c - (c - r.top) * k, bottom: c + (r.bottom - c) * k }, full);
  }
  // Déplacement de `dm` mètres (positif : vers le fond)
  function panDepth(r, dm, full) {
    return clampDepth({ top: r.top + dm, bottom: r.bottom + dm }, full);
  }
  // Ordonnée (fraction de la hauteur) d'une profondeur, et inversement
  function depthAt(r, f) { return r.top + (r.bottom - r.top) * f; }

  // ---------------------------------------------------------------- gestes
  // Deux doigts (Q65 e) : `a0`, `b0` points de départ, `a`, `b` points actuels ({x, y}) ; « depth » si l'écartement et
  // le déplacement du milieu changent surtout à la verticale, « time » sinon ; null tant que le geste est trop petit
  function twoFingerMode(a0, b0, a, b, minPx) {
    const sx = Math.abs(Math.abs(a.x - b.x) - Math.abs(a0.x - b0.x));
    const sy = Math.abs(Math.abs(a.y - b.y) - Math.abs(a0.y - b0.y));
    const mx = Math.abs((a.x + b.x) / 2 - (a0.x + b0.x) / 2);
    const my = Math.abs((a.y + b.y) / 2 - (a0.y + b0.y) / 2);
    if (Math.max(sx + mx, sy + my) < (minPx === undefined ? 10 : minPx)) return null;
    return sy + my > sx + mx ? 'depth' : 'time';
  }
  // Double appui ou double-clic : deux appuis à moins de 350 ms et 30 px
  function isDoubleTap(prev, cur) {
    return !!prev && cur.t - prev.t <= 350 && Math.hypot(cur.x - prev.x, cur.y - prev.y) <= 30;
  }

  // ---------------------------------------------------------------- disposition
  // Clé d'une bande : journal (session/journal ; sonar en direct : « live:<connexion> », quelle que soit la session)
  // et voie
  function logKey(session, log) { return log.startsWith('live:') ? log : session + '/' + log; }
  function bandKey(session, log, channel) { return logKey(session, log) + '#' + channel; }
  function defaultHeight(chan) { return chan === 5 ? 240 : (chan >= 3 ? 140 : 180); }
  function clampHeight(h) { return Math.round(Math.min(H_MAX, Math.max(H_MIN, h))); }
  function emptyLayout() { return { order: [], heights: {}, hidden: [], depth: {}, checked: {} }; }
  const isNum = (v) => typeof v === 'number' && isFinite(v);
  const isStr = (v) => typeof v === 'string' && v.length > 0 && v.length < 1024;
  // Lecture du texte gardé : toute valeur de mauvais type est ignorée (jamais d'erreur)
  function parseLayout(text) {
    const L = emptyLayout();
    let j = null;
    try { j = JSON.parse(text || 'null'); } catch (e) { return L; }
    if (!j || typeof j !== 'object' || j.v !== LAYOUT_VERSION) return L;
    if (Array.isArray(j.order)) L.order = [...new Set(j.order.filter(isStr))];
    if (Array.isArray(j.hidden)) L.hidden = [...new Set(j.hidden.filter(isStr))];
    if (j.heights && typeof j.heights === 'object')
      for (const [k, h] of Object.entries(j.heights)) if (isStr(k) && isNum(h)) L.heights[k] = clampHeight(h);
    if (j.depth && typeof j.depth === 'object')
      for (const [k, r] of Object.entries(j.depth))
        if (isStr(k) && r && isNum(r.top) && isNum(r.bottom) && r.bottom > r.top) L.depth[k] = { top: r.top, bottom: r.bottom };
    if (j.checked && typeof j.checked === 'object')
      for (const [k, ids] of Object.entries(j.checked))
        if (isStr(k) && Array.isArray(ids)) L.checked[k] = [...new Set(ids.filter(isStr))];
    return L;
  }
  function serializeLayout(L) {
    return JSON.stringify({ v: LAYOUT_VERSION, order: L.order, heights: L.heights, hidden: L.hidden, depth: L.depth,
                            checked: L.checked });
  }
  // Disposition par défaut (Q65 h) : ordre, hauteurs, voies cachées et zoom de profondeur oubliés ; journaux cochés
  // gardés
  function resetLayout(L) { const r = emptyLayout(); r.checked = L.checked; return r; }
  // Bandes dans l'ordre montré : celles de l'ordre gardé d'abord, les autres ensuite (dans l'ordre donné : journaux
  // dans l'ordre de la liste, voies dans l'ordre habituel)
  function orderBands(keys, order) {
    const pos = new Map(order.map((k, i) => [k, i]));
    const known = keys.filter((k) => pos.has(k)).sort((a, b) => pos.get(a) - pos.get(b));
    return known.concat(keys.filter((k) => !pos.has(k)));
  }
  // Ordre gardé après le déplacement de `key` vers le rang `to` parmi les bandes montrées `shown` (dans l'ordre) ;
  // les bandes absentes de la vue gardent leur place relative dans l'ordre gardé
  function moveTo(order, shown, key, to) {
    const s = shown.filter((k) => k !== key);
    to = Math.max(0, Math.min(s.length, to));
    s.splice(to, 0, key);
    const rest = order.filter((k) => !s.includes(k));
    return s.concat(rest);
  }
  function moveBy(order, shown, key, d) {
    const i = shown.indexOf(key);
    return i < 0 ? order.slice() : moveTo(order, shown, key, i + d);
  }
  // Rang d'arrivée d'une bande glissée : `mids` milieux verticaux des autres bandes (dans l'ordre), `y` pointeur
  function dropIndex(mids, y) {
    let i = 0;
    while (i < mids.length && y > mids[i]) ++i;
    return i;
  }
  // Voies d'un journal dans l'ordre des bandes
  function sortChannels(chs) {
    return chs.filter((c) => ORDER.includes(c.chan)).sort((a, b) => ORDER.indexOf(a.chan) - ORDER.indexOf(b.chan));
  }

  // ---------------------------------------------------------------- contacts (T19e, A-VALIDER Q69)
  const LOUPE_M = 10, LOUPE_PINGS = 20;  // demi-largeurs de la loupe
  function isSide(chan) { return chan >= 3 && chan <= 5; }
  // Ordonnée sur la bande d'une distance oblique signée (bâbord < 0), et inversement
  function slantToY(ch, s) {
    if (ch.chan === 5) return s;
    return ch.bottom_m <= 0 ? -Math.abs(s) : Math.abs(s);
  }
  function yToSlant(ch, y) {
    if (ch.chan === 5) return y;
    return ch.chan === 3 ? -Math.abs(y) : Math.abs(y);
  }
  // Loupe autour de (heure du journal `t`, ordonnée `y`) : ± 20 pings, ± 10 m gardés dans l'étendue de la voie
  function loupe(ch, t, y) {
    const half = LOUPE_PINGS * Math.max(0.01, ch.ping_s || 0.1) * 1e6;
    const r = clampDepth({ top: y - LOUPE_M, bottom: y + LOUPE_M }, { top: ch.top_m, bottom: ch.bottom_m });
    return { t0: Math.round(t - half), t1: Math.round(t + half), top: r.top, bottom: r.bottom };
  }
  // Zoom et déplacement de la loupe (T19e, suite, A-VALIDER Q70 a) : vue gardée à ± 60 s du contact (heure `t`), au
  // moins 4 pings de large ; au moins 2 m de haut, dans la portée de la voie
  const LOUPE_MAX_S = 60, LOUPE_MIN_PINGS = 4, LOUPE_MIN_M = 2, OUTLINE_MAX = 64;
  function loupeClamp(lp, ch, t) {
    const ping = Math.max(0.01, ch.ping_s || 0.1) * 1e6, lim = LOUPE_MAX_S * 1e6;
    const span = Math.min(Math.max(lp.t1 - lp.t0, LOUPE_MIN_PINGS * ping), 2 * lim);
    const t0 = Math.max(t - lim, Math.min(lp.t0, t + lim - span));
    const full = { top: ch.top_m, bottom: ch.bottom_m }, fs = full.bottom - full.top;
    const ds = Math.min(Math.max(lp.bottom - lp.top, Math.min(LOUPE_MIN_M, fs)), fs);
    const top = Math.max(full.top, Math.min(lp.top, full.bottom - ds));
    return { t0: Math.round(t0), t1: Math.round(t0 + span), top, bottom: top + ds };
  }
  // facteur `k` (< 1 : plus près) autour du point (`fx`, `fy` : fractions de la largeur et de la hauteur) ;
  // `depthOnly` : profondeur seule (Maj + molette)
  function loupeZoom(lp, k, fx, fy, ch, t, depthOnly) {
    const ct = lp.t0 + (lp.t1 - lp.t0) * fx, cy = lp.top + (lp.bottom - lp.top) * fy, kt = depthOnly ? 1 : k;
    return loupeClamp({ t0: ct - (ct - lp.t0) * kt, t1: ct + (lp.t1 - ct) * kt,
                        top: cy - (cy - lp.top) * k, bottom: cy + (lp.bottom - cy) * k }, ch, t);
  }
  // déplacement de `dt` µs et `dy` m
  function loupePan(lp, dt, dy, ch, t) {
    return loupeClamp({ t0: lp.t0 + dt, t1: lp.t1 + dt, top: lp.top + dy, bottom: lp.bottom + dy }, ch, t);
  }
  // Contour (Q70 b) : sommets en pixels [{x, y}] ; sommet à moins de `tol` du point (le plus proche) ou -1
  function vertexAt(px, x, y, tol) {
    let best = -1, bd = tol;
    px.forEach((p, k) => { const d = Math.hypot(p.x - x, p.y - y); if (d <= bd) { best = k; bd = d; } });
    return best;
  }
  // Clic sans glisser dans la loupe en mode contour : « close » (sur le premier sommet, 3 au moins), « add », ou
  // « none » (contour fermé ou plein)
  function outlineClick(px, closed, x, y, tol) {
    if (closed) return 'none';
    if (px.length >= 3 && Math.hypot(px[0].x - x, px[0].y - y) <= tol) return 'close';
    return px.length < OUTLINE_MAX ? 'add' : 'none';
  }
  // Double-clic : les sommets posés par ses deux clics (à moins de `tol` du précédent) sont retirés avant de fermer
  function trimDouble(px, tol) {
    let n = px.length;
    while (n >= 2 && Math.hypot(px[n - 1].x - px[n - 2].x, px[n - 1].y - px[n - 2].y) <= tol) --n;
    return n;
  }
  // Trait de l'ombre posé ou déplacé à l'ordonnée `y`, du même bord que le contact `y0` : premier appui « début »,
  // deuxième « fin », ensuite le trait le plus proche (`grab` : celui déjà tenu) ; rend { start, end, grab }
  function placeShadow(m, y, y0, grab) {
    if (y0 < 0) y = Math.min(y, -0.01); else y = Math.max(y, 0.01);
    const r = { start: m.start, end: m.end, grab };
    if (!grab) {
      if (r.start === null) r.grab = 'start';
      else if (r.end === null) r.grab = 'end';
      else r.grab = Math.abs(y - r.start) <= Math.abs(y - r.end) ? 'start' : 'end';
    }
    r[r.grab] = y;
    return r;
  }
  // Contact sous le pointeur : le plus proche de (x, y) à moins de `rad` parmi `marks` ({x, y, …}) ; null sinon
  function hit(marks, x, y, rad) {
    let best = null, bd = rad;
    for (const m of marks) { const d = Math.hypot(m.x - x, m.y - y); if (d <= bd) { best = m; bd = d; } }
    return best;
  }
  // Contacts montrés : session choisie, et ceux des sonars en direct de la liste
  function contactsShown(list, session, liveIds) {
    return list.filter((c) => c.session === session || liveIds.includes(c.log));
  }
  // Suggestions de la recherche d'objets (T19k) : même objet que `b` (même règle que le service : journal, bord, moins de
  // 3 s et de 3 m d'écart) ; `t0_us`, `t1_us` : premier et dernier ping
  function sameObject(a, b) {
    return a.log === b.log && a.slant_m * b.slant_m > 0 && Math.abs(a.slant_m - b.slant_m) < 3 &&
      a.t0_us - 3e6 < b.t1_us && b.t0_us - 3e6 < a.t1_us;
  }
  // Liste rangée par journal puis par heure ; objet vu sur deux voies : gardé une fois, là où il a le plus de pings
  function mergeTargets(list) {
    const out = [];
    for (const t of list) {
      const k = out.findIndex((x) => x.channel !== t.channel && sameObject(x, t));
      if (k < 0) out.push(t); else if (t.pings > out[k].pings) out[k] = t;
    }
    const logs = [...new Set(list.map((t) => t.log))];
    return out.sort((a, b) => logs.indexOf(a.log) - logs.indexOf(b.log) || a.t_log_us - b.t_log_us);
  }
  // Suggestions sans celles devenues des contacts (gardées ici ou sur un autre appareil)
  function targetsLeft(list, contacts) {
    return list.filter((t) => !contacts.some((c) => c.session === t.session &&
      sameObject(t, { log: c.log, slant_m: c.slant_m, t0_us: c.t_log_us, t1_us: c.t_log_us })));
  }
  // Demande de contact dans l'adresse (« #contact=<id> », ouverte par BathyView) ; '' sinon
  function contactHash(hash) {
    const m = /^#contact=([0-9a-zA-Z-]{1,64})$/.exec(hash || '');
    return m ? m[1] : '';
  }
  // Longueur ou largeur saisie : null si vide, NaN si invalide (0 à 1000 m, virgule acceptée)
  function parseSize(text) {
    const s = String(text).trim().replace(',', '.');
    if (!s) return null;
    const v = /^[0-9]*\.?[0-9]+$/.test(s) ? Number(s) : NaN;
    return v > 0 && v <= 1000 ? v : NaN;
  }

  const api = { axisKind, entryKind, toAxis, toLog, canAdd, axisOf, extent, minSpan, clampView, zoomTime, initialView,
                atEnd, follow, overlaps, fullRange, clampDepth, zoomDepth, panDepth, depthAt, twoFingerMode,
                isDoubleTap, logKey, bandKey, defaultHeight, clampHeight, emptyLayout, parseLayout, serializeLayout,
                resetLayout, orderBands, moveTo, moveBy, dropIndex, sortChannels, isSide, slantToY, yToSlant,
                loupe, loupeClamp, loupeZoom, loupePan, vertexAt, outlineClick, trimDouble, OUTLINE_MAX, placeShadow, hit, contactsShown, sameObject,
                mergeTargets, targetsLeft, contactHash, parseSize, H_MIN, H_MAX, LIVE_SPAN };
  if (typeof module === 'object' && module.exports) module.exports = api;
  else root.HbEcho = api;
})(typeof window === 'object' ? window : globalThis);
