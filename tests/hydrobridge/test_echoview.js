// OpenBathy - HydroBridge : essai de la logique de l'échogramme de la page web (T19j, A-VALIDER Q62, Q65)
// Copyright (C) 2026 Marcaurelio Franzetti - SPDX-License-Identifier: GPL-2.0-or-later
//
// node test_echoview.js <apps/hydrobridge/web/echoview.js>
// Axe du temps commun à des journaux d'heures différentes (recalé, daté non recalé, sans date, en direct), vue de
// départ, bornes et suivi du direct ; échelle de profondeur : zoom autour du pointeur, déplacement, bornes ; gestes à
// deux doigts et double appui ; disposition gardée (lecture prudente, aller-retour, ordre, déplacements, remise à zéro).
'use strict';

const path = require('path');
const E = require(path.resolve(process.argv[2] || path.join(__dirname, '../../apps/hydrobridge/web/echoview.js')));

let fails = 0, checks = 0;
function check(ok, what) {
  ++checks;
  if (!ok) { ++fails; console.error('ÉCHEC : ' + what); }
}
const near = (a, b, e) => Math.abs(a - b) <= (e === undefined ? 1e-6 : e);
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);

// ---- journaux d'essai (réponses « sonar_log » réduites)
const S = 1e6;
const T0 = Date.UTC(2026, 10, 26, 10, 0, 0) * 1000;  // µs UTC
// journal recalé : heure du journal en retard de 12,5 s sur le GNSS, horloge qui dérive de 100 ppm
const recal = { log: 'a', date_known: true, t0_us: T0 + 100 * S, t1_us: T0 + 400 * S,
                gnss_t0_us: T0 + 112.5 * S, gnss_t1_us: T0 + 112.5 * S + 300 * S * (1 + 1e-4),
                channels: [{ channel: 0, chan: 0, ping_s: 0.1, top_m: 0.3, bottom_m: 48.8 }] };
// sonar en direct : heure GNSS, identité
const live = { log: 'live:ping', live: true, date_known: true, t0_us: T0 + 350 * S, t1_us: T0 + 500 * S,
               gnss_t0_us: T0 + 350 * S, gnss_t1_us: T0 + 500 * S,
               channels: [{ channel: 5, chan: 5, ping_s: 0.2, top_m: -40, bottom_m: 40 }] };
// journal daté non recalé
const dated = { log: 'b', date_known: true, t0_us: T0 + 50 * S, t1_us: T0 + 150 * S, gnss_t0_us: null, gnss_t1_us: null,
                channels: [{ channel: 2, chan: 2, ping_s: 0.05, top_m: 0, bottom_m: 20 }] };
// journal sans date (heure relative)
const rel = { log: 'c', date_known: false, t0_us: 0, t1_us: 60 * S, gnss_t0_us: null, gnss_t1_us: null,
              channels: [{ channel: 0, chan: 0, ping_s: 0.1, top_m: 0, bottom_m: 30 }] };

// ---- axe du temps
check(E.axisKind(recal) === 'gnss' && E.axisKind(live) === 'gnss' && E.axisKind(dated) === 'log' && E.axisKind(rel) === 'rel',
      'sorte d\'heure de chaque journal');
check(near(E.toAxis(recal, recal.t0_us), recal.gnss_t0_us) && near(E.toAxis(recal, recal.t1_us), recal.gnss_t1_us),
      'bouts du journal recalé sur l\'axe GNSS');
{
  const t = recal.t0_us + 123.456789 * S;
  check(near(E.toLog(recal, E.toAxis(recal, t)), t, 1e-3), 'aller-retour journal → axe → journal (recalé)');
  check(near(E.toAxis(recal, t) - t, 12.5 * S + 123.456789 * S * 1e-4, 1), 'décalage et dérive appliqués');
}
check(E.toAxis(live, live.t0_us + 7) === live.t0_us + 7 && E.toLog(dated, 42) === 42, 'direct et daté : heure telle quelle');
{
  // un seul ping : décalage seul
  const one = Object.assign({}, recal, { t1_us: recal.t0_us, gnss_t1_us: recal.gnss_t0_us });
  check(near(E.toAxis(one, one.t0_us + 5), one.gnss_t0_us + 5) && near(E.toLog(one, one.gnss_t0_us + 5), one.t0_us + 5),
        'journal d\'un seul ping');
}
check(E.entryKind({ live: true }) === 'gnss' && E.entryKind({ alignment: { hb_navigation: true } }) === 'gnss' &&
      E.entryKind({ alignment: { hb_navigation: false }, start_utc: '2026-11-26T10:00:00Z' }) === 'log' &&
      E.entryKind({ alignment: { hb_navigation: false } }) === 'rel', 'sorte d\'heure prévue d\'après la liste');
check(E.canAdd([], 'rel') && !E.canAdd(['gnss'], 'rel') && !E.canAdd(['rel'], 'gnss') && E.canAdd(['gnss', 'log'], 'log'),
      'journal sans date montré seul (Q65 d)');
check(E.axisOf([recal, dated]) === 'gnss' && E.axisOf([dated]) === 'log' && E.axisOf([rel]) === 'rel', 'sorte de l\'axe');
{
  const ext = E.extent([recal, live, dated]);
  check(near(ext.t0, dated.t0_us) && near(ext.t1, live.t1_us), 'étendue commune de journaux d\'heures différentes');
  check(E.extent([]) === null && E.extent([{ channels: [] }]) === null, 'étendue vide');
  // la même heure de l'axe tombe au bon ping dans chaque journal
  const a = T0 + 360 * S;
  check(near(E.toLog(recal, a), recal.t0_us + (360 - 112.5) * S / (1 + 1e-4), 1) && E.toLog(live, a) === a,
        'une heure de l\'axe : heure de chaque journal');
}

// ---- vue du temps
{
  const ext = { t0: 0, t1: 1000 * S };
  check(same(E.clampView({ t0: -50 * S, t1: 50 * S }, ext, S), { t0: 0, t1: 100 * S }), 'vue ramenée au début');
  check(same(E.clampView({ t0: 980 * S, t1: 1080 * S }, ext, S), { t0: 900 * S, t1: 1000 * S }), 'vue ramenée à la fin');
  check(same(E.clampView({ t0: 10 * S, t1: 10.1 * S }, ext, 4 * S), { t0: 10 * S, t1: 14 * S }), 'largeur minimale');
  check(same(E.clampView({ t0: -5000 * S, t1: 5000 * S }, ext, S), { t0: 0, t1: 1000 * S }), 'largeur maximale : tout');
  check(E.minSpan([recal, live]) === 20 * 0.2 * S && E.minSpan([dated]) === S, '20 pings de la voie la plus lente, 1 s');
  const z = E.zoomTime({ t0: 0, t1: 100 }, 0.5, 0.25);
  check(near(z.t0, 12.5) && near(z.t1, 62.5), 'zoom du temps autour du pointeur (point fixe à 25 %)');
  check(same(E.initialView(ext, false), { t0: 0, t1: 300 * S }), 'vue de départ : 5 premières minutes');
  check(same(E.initialView({ t0: 0, t1: 100 * S }, false), { t0: 0, t1: 100 * S }), 'vue de départ : tout le journal');
  check(same(E.initialView(ext, true), { t0: 940 * S, t1: 1000 * S }), 'vue de départ du direct : 60 dernières secondes');
  check(E.atEnd({ t0: 900 * S, t1: 999.5 * S }, ext) && !E.atEnd({ t0: 800 * S, t1: 900 * S }, ext), 'vue au bout du direct');
  check(same(E.follow({ t0: 900 * S, t1: 999.5 * S }, { t0: 0, t1: 1010 * S }), { t0: 910.5 * S, t1: 1010 * S }),
        'suivi du direct : largeur gardée');
  check(E.overlaps({ t0: 10, t1: 20 }, { t0: 15, t1: 30 }) && !E.overlaps({ t0: 10, t1: 20 }, { t0: 20, t1: 30 }),
        'vue et étendue');
}

// ---- profondeur
{
  const full = E.fullRange({ chan: 0, top_m: 0.3, bottom_m: 48.8 });
  check(same(full, { top: 0, bottom: 48.8 }), 'sondeur depuis 0 m');
  check(same(E.fullRange({ chan: 5, top_m: -40, bottom_m: 40 }), { top: -40, bottom: 40 }), 'latéral : ± portée');
  // zoom autour du pointeur : la profondeur sous le pointeur ne bouge pas
  const r = { top: 0, bottom: 21.3 };
  const at = 0.6, under = E.depthAt(r, at);
  const z = E.zoomDepth(r, 0.5, at, full);
  check(near(E.depthAt(z, at), under) && near(z.bottom - z.top, 10.65), 'zoom de la profondeur autour du pointeur');
  check(same(E.zoomDepth(r, 100, 0.5, full), full), 'zoom arrière borné à la voie entière');
  const tiny = E.zoomDepth(r, 1e-6, 0.5, full);
  check(near(tiny.bottom - tiny.top, 0.2) && tiny.top >= 0, 'largeur minimale de la profondeur');
  check(same(E.panDepth({ top: 10, bottom: 20 }, 5, full), { top: 15, bottom: 25 }), 'déplacement vers le fond');
  check(same(E.panDepth({ top: 10, bottom: 20 }, -50, full), { top: 0, bottom: 10 }), 'déplacement borné en haut');
  const p = E.panDepth({ top: 40, bottom: 48 }, 50, full);
  check(near(p.top, 40.8) && near(p.bottom, 48.8), 'déplacement borné en bas');
  check(same(E.clampDepth({ top: -100, bottom: 100 }, full), full), 'zoom plus large que la voie : voie entière');
}

// ---- gestes
{
  const P = (x, y) => ({ x, y });
  check(E.twoFingerMode(P(100, 100), P(100, 200), P(100, 90), P(100, 210)) === 'depth', 'écartement vertical : profondeur');
  check(E.twoFingerMode(P(100, 100), P(200, 100), P(90, 100), P(210, 100)) === 'time', 'écartement horizontal : temps');
  check(E.twoFingerMode(P(100, 100), P(200, 100), P(100, 130), P(200, 130)) === 'depth', 'deux doigts déplacés en vertical');
  check(E.twoFingerMode(P(100, 100), P(200, 100), P(102, 101), P(201, 102)) === null, 'geste trop petit : pas encore choisi');
  check(E.isDoubleTap({ t: 0, x: 10, y: 10 }, { t: 300, x: 20, y: 20 }) && !E.isDoubleTap({ t: 0, x: 10, y: 10 }, { t: 400, x: 10, y: 10 }) &&
        !E.isDoubleTap({ t: 0, x: 10, y: 10 }, { t: 100, x: 60, y: 10 }) && !E.isDoubleTap(null, { t: 0, x: 0, y: 0 }),
        'double appui : 350 ms et 30 px');
}

// ---- disposition
{
  check(E.bandKey('S1', 'jour.sl2', 2) === 'S1/jour.sl2#2' && E.bandKey('S1', 'live:ping', 0) === 'live:ping#0',
        'clé de bande (direct : sans session)');
  check(E.defaultHeight(0) === 180 && E.defaultHeight(3) === 140 && E.defaultHeight(4) === 140 && E.defaultHeight(5) === 240,
        'hauteurs de départ');
  check(E.clampHeight(10) === 60 && E.clampHeight(5000) === 1000 && E.clampHeight(200.4) === 200, 'hauteur bornée');
  const L = E.emptyLayout();
  L.order = ['S/a#0', 'live:p#5'];
  L.heights['S/a#0'] = 320;
  L.hidden = ['S/b#2'];
  L.depth['S/a#0'] = { top: 2, bottom: 12.5 };
  L.checked.S = ['a', 'b'];
  L.checked['live:'] = ['live:p'];
  check(same(E.parseLayout(E.serializeLayout(L)), L), 'disposition relue telle qu\'écrite');
  check(same(E.parseLayout(null), E.emptyLayout()) && same(E.parseLayout('{pas du json'), E.emptyLayout()) &&
        same(E.parseLayout('{"v":2,"order":["x"]}'), E.emptyLayout()), 'texte absent, illisible ou d\'une autre version');
  const bad = E.parseLayout(JSON.stringify({ v: 1, order: ['ok', 3, '', 'ok'], heights: { a: 'x', b: 2000, c: 100 },
    hidden: 'x', depth: { a: { top: 5, bottom: 1 }, b: { top: 1 }, c: { top: 0, bottom: 4 } }, checked: { S: ['a', 7], T: 'x' } }));
  check(same(bad.order, ['ok']) && same(bad.heights, { b: 1000, c: 100 }) && same(bad.hidden, []) &&
        same(bad.depth, { c: { top: 0, bottom: 4 } }) && same(bad.checked, { S: ['a'] }), 'valeurs fausses ignorées');
  const R = E.resetLayout(L);
  check(same(R.order, []) && same(R.heights, {}) && same(R.hidden, []) && same(R.depth, {}) && same(R.checked, L.checked),
        'disposition par défaut : journaux cochés gardés');
  // ordre : gardé d'abord, nouvelles bandes ensuite
  check(same(E.orderBands(['a', 'b', 'c', 'd'], ['c', 'x', 'a']), ['c', 'a', 'b', 'd']), 'ordre gardé puis bandes nouvelles');
  const shown = ['a', 'b', 'c'];
  check(same(E.moveBy(['x', 'a', 'b', 'c'], shown, 'c', -1), ['a', 'c', 'b', 'x']), 'monter une bande');
  check(same(E.moveBy([], shown, 'a', 1), ['b', 'a', 'c']), 'descendre une bande (aucun ordre gardé)');
  check(same(E.moveBy([], shown, 'a', -1), ['a', 'b', 'c']) && same(E.moveBy([], shown, 'c', 1), ['a', 'b', 'c']),
        'déplacement borné aux bouts');
  check(same(E.moveTo([], shown, 'a', 2), ['b', 'c', 'a']), 'bande glissée à la fin');
  check(E.dropIndex([100, 200, 300], 50) === 0 && E.dropIndex([100, 200, 300], 250) === 2 && E.dropIndex([100, 200], 900) === 2,
        'rang d\'arrivée d\'une bande glissée');
  check(same(E.sortChannels([{ chan: 4 }, { chan: 0 }, { chan: 9 }, { chan: 5 }, { chan: 3 }]).map((c) => c.chan), [0, 5, 3, 4]),
        'voies dans l\'ordre des bandes');
}

// ---- contacts (T19e)
{
  const both = { chan: 5, ping_s: 0.1, top_m: -30, bottom_m: 30 };
  const port = { chan: 3, ping_s: 0.1, top_m: 0, bottom_m: 30 }, portUp = { chan: 3, ping_s: 0.1, top_m: -30, bottom_m: 0 };
  const stbd = { chan: 4, ping_s: 0.1, top_m: 0, bottom_m: 30 };
  check([0, 1, 2, 9].every((c) => !E.isSide(c)) && [3, 4, 5].every((c) => E.isSide(c)), 'voies latérales');
  check(E.yToSlant(both, -12) === -12 && E.yToSlant(both, 12) === 12 && E.yToSlant(port, 12) === -12 &&
        E.yToSlant(portUp, -12) === -12 && E.yToSlant(stbd, 12) === 12, 'distance oblique signée, bâbord < 0');
  for (const ch of [both, port, portUp]) check(E.yToSlant(ch, E.slantToY(ch, -7.5)) === -7.5, 'aller-retour à bâbord, voie ' + ch.chan);
  for (const ch of [both, stbd]) check(E.yToSlant(ch, E.slantToY(ch, 7.5)) === 7.5, 'aller-retour à tribord, voie ' + ch.chan);
  const l = E.loupe(both, T0, -12);
  check(same(l, { t0: T0 - 2 * S, t1: T0 + 2 * S, top: -22, bottom: -2 }), 'loupe : ± 20 pings, ± 10 m');
  const e = E.loupe(stbd, T0, 28);
  check(near(e.bottom, 30) && near(e.bottom - e.top, 20), 'loupe gardée dans la portée');
  let m = { start: null, end: null };
  // zoom et déplacement de la loupe (Q70 a) : bornes, point sous le pointeur fixe
  {
    const z = E.loupeZoom(l, 0.5, 0.25, 0.5, both, T0, false);
    check(near(z.t1 - z.t0, 2 * S) && near(z.t0 + 0.25 * (z.t1 - z.t0), l.t0 + 0.25 * (l.t1 - l.t0)) && near(z.bottom - z.top, 10),
          'loupe : zoom autour du pointeur');
    const d = E.loupeZoom(l, 0.5, 0.5, 0.5, both, T0, true);
    check(d.t0 === l.t0 && d.t1 === l.t1 && near(d.bottom - d.top, 10), 'loupe : Maj + molette, profondeur seule');
    let tiny = l;
    for (let k = 0; k < 30; ++k) tiny = E.loupeZoom(tiny, 0.5, 0.5, 0.5, both, T0, false);
    check(tiny.t1 - tiny.t0 >= 4 * 0.1 * 1e6 - 1 && near(tiny.bottom - tiny.top, 2), 'loupe : au plus près 4 pings et 2 m');
    let wide = l;
    for (let k = 0; k < 30; ++k) wide = E.loupeZoom(wide, 2, 0.5, 0.5, both, T0, false);
    check(near(wide.t1 - wide.t0, 120e6) && wide.top >= both.top_m && wide.bottom <= both.bottom_m, 'loupe : au plus ± 60 s et la portée');
    const far = E.loupePan(l, 500e6, 500, both, T0);
    check(far.t1 <= T0 + 60e6 && near(far.bottom, both.bottom_m), 'loupe : déplacement borné');
  }
  // contour (Q70 b) : ajout, fermeture sur le premier sommet, sommet saisi, double-clic
  {
    const px = [{ x: 10, y: 10 }, { x: 50, y: 10 }, { x: 50, y: 40 }];
    check(E.outlineClick(px.slice(0, 2), false, 11, 11, 8) === 'add' && E.outlineClick(px, false, 12, 9, 8) === 'close' &&
          E.outlineClick(px, true, 30, 30, 8) === 'none', 'contour : ajout et fermeture');
    check(E.vertexAt(px, 48, 38, 8) === 2 && E.vertexAt(px, 30, 30, 8) === -1, 'contour : sommet sous le pointeur');
    check(E.trimDouble(px.concat([{ x: 70, y: 70 }, { x: 71, y: 70 }]), 6) === 4 && E.trimDouble(px, 6) === 3, 'contour : double-clic');
    const full = []; for (let k = 0; k < E.OUTLINE_MAX; ++k) full.push({ x: k * 20, y: 0 });
    check(E.outlineClick(full, false, 5, 300, 8) === 'none', 'contour : 64 sommets au plus');
  }
  m = E.placeShadow(m, -14, -12, null);
  check(m.start === -14 && m.end === null && m.grab === 'start', 'premier appui : début');
  m = E.placeShadow(m, -20, -12, null);
  check(m.start === -14 && m.end === -20 && m.grab === 'end', 'deuxième appui : fin');
  m = E.placeShadow(m, -15, -12, null);
  check(m.start === -15 && m.end === -20 && m.grab === 'start', 'trait le plus proche déplacé');
  m = E.placeShadow(m, -19, -12, 'start');
  check(m.start === -19 && m.grab === 'start', 'trait tenu : garde la main');
  check(E.placeShadow(m, 3, -12, 'end').end < 0 && E.placeShadow({ start: null, end: null }, -3, 12, null).start > 0,
        'ombre gardée du bord du contact');
  const marks = [{ x: 10, y: 10, n: 'a' }, { x: 20, y: 10, n: 'b' }];
  check(E.hit(marks, 17, 10, 8).n === 'b' && E.hit(marks, 60, 10, 8) === null && E.hit([], 0, 0, 8) === null, 'contact sous le pointeur');
  const list = [{ session: 'A', log: 'x' }, { session: 'B', log: 'x' }, { session: 'B', log: 'live:p' }];
  check(same(E.contactsShown(list, 'A', []), [list[0]]) && same(E.contactsShown(list, 'A', ['live:p']), [list[0], list[2]]),
        'contacts de la session et du direct');
  check(E.parseSize(' ') === null && E.parseSize('20,5') === 20.5 && E.parseSize('.5') === 0.5 &&
        ['0', '-1', 'abc', '1001', '1e2', '1 2'].every((x) => Number.isNaN(E.parseSize(x))), 'longueur saisie');
}

// ---- suggestions de la recherche d'objets, contact demandé depuis la carte (T19k)
{
  const t = (o) => Object.assign({ session: 'A', log: 'x', channel: 5, t_log_us: 1e8, t0_us: 1e8, t1_us: 1.01e8, slant_m: 20, pings: 4 }, o);
  check(E.sameObject(t({}), t({ slant_m: 22.9 })) && !E.sameObject(t({}), t({ slant_m: 23.1 })) && !E.sameObject(t({}), t({ slant_m: -20 })) &&
        !E.sameObject(t({}), t({ log: 'y' })) && E.sameObject(t({}), t({ t0_us: 1.03e8, t1_us: 1.04e8 })) &&
        !E.sameObject(t({}), t({ t0_us: 1.05e8, t1_us: 1.06e8 })), 'même objet');
  const a = t({ channel: 3, pings: 4 }), b = t({ channel: 7, pings: 9 }), c = t({ channel: 3, t_log_us: 5e7, t0_us: 5e7, t1_us: 5e7 });
  const d = t({ log: 'w', t_log_us: 1 , t0_us: 1, t1_us: 1 });
  check(same(E.mergeTargets([a, c, b, d]), [c, b, d]), 'deux voies : une suggestion ; rangées');
  check(E.mergeTargets([a, t({ channel: 3, slant_m: 21 })]).length === 2, 'même voie : deux objets voisins gardés');
  check(E.targetsLeft([a, c], [{ session: 'A', log: 'x', t_log_us: 1e8, slant_m: 21 }]).length === 1 &&
        E.targetsLeft([a, c], [{ session: 'B', log: 'x', t_log_us: 1e8, slant_m: 21 }]).length === 2, 'suggestion devenue un contact');
  check(E.contactHash('#contact=0a-B') === '0a-B' && E.contactHash('#contact=') === '' && E.contactHash('#contact=a&b') === '' &&
        E.contactHash('#echogram') === '' && E.contactHash('') === '', "adresse d'une demande");
}

console.log(checks + ' contrôles, ' + fails + ' échec(s)');
process.exit(fails ? 1 : 0);
