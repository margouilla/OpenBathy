#!/usr/bin/env python3
# OpenBathy - outils : relecture des exports pour la recherche (T19h)
# Copyright (C) 2026 Marcaurelio Franzetti
# SPDX-License-Identifier: GPL-2.0-or-later
"""Relit les exports de HydroBridge et de BathyView sans leur code et sans paquet tiers (A-VALIDER Q71).

Reconnus par leur nom : …sondes….csv, …contacts….gpx, …contacts….geojson, …recettes….json, …mosaique….tif,
…classes….tif, …classes….csv, …csb….geojson, …csb….csv (avec …csb….json à côté).

- CSV : colonnes, unités et bornes, référence des profondeurs, états, ordre du temps ;
- GPX et GeoJSON des contacts : champs, WGS84, anneaux fermés, antihoraires et sans croisement, Point et Polygon de
  même identifiant ;
- recettes : ni chemin de la machine, ni jeton, ni adresse de connexion ;
- mosaïque et classes de fond : TIFF géoréférencé en WGS84 ;
- légende des classes de fond : phrase de prudence, colonnes, classes numérotées de 1 à 6 puis 255 (Indéterminé) ;
- CSB : schéma officiel 3.1.0 (deps/csbschema-1.1.2), coordonnées, profondeurs, heures ;
- partout : données simulées si et seulement si le nom finit par _SIMULATION (CSB : aussi identifiant et commentaire).

Usage : check_data_exports.py [--expect csv,gpx,geojson,recipes,tif,classes,csb,csbcsv] [--selftest] <fichier ou dossier>…
Code de sortie 0 si tout est conforme, 1 sinon.
"""
import argparse
import copy
import csv
import datetime
import json
import math
import pathlib
import re
import struct
import sys
import xml.etree.ElementTree as ET

ROOT = pathlib.Path(__file__).resolve().parent.parent
SCHEMAS = ROOT / 'deps' / 'csbschema-1.1.2'
CSV_HEADER = ('time_utc,lat,lon,z_m,zref,quality,simulated,dead_reckoning,fix,tvu_m,stream,chan,f_khz,bi_db,e1,e2,'
              'thu_m').split(',')
QUALITY = {'valid', 'doubtful', 'rejected', 'interpolated'}
KINDS = {'wreck', 'rock', 'structure', 'other'}
CONTACT_KEYS = {'id', 'part', 'kind', 'label', 'note', 'length_m', 'width_m', 'height_m', 'time_utc', 'session',
                'simulated'}
SIM_ID = 'SIMULATION-00000000-0000-0000-0000-000000000000'
SIM_COMMENT = 'SIMULATED DATA - DO NOT SUBMIT'
GPX = '{http://www.topografix.com/GPX/1/1}'


class Bad(Exception):
    pass


def need(ok, text):
    if not ok:
        raise Bad(text)


def when(text):
    need(re.fullmatch(r'\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d(\.\d{1,6})?Z', text or ''), f'heure UTC invalide : {text!r}')
    return datetime.datetime.fromisoformat(text[:-1] + '+00:00')


def number(v, lo, hi, what):
    need(isinstance(v, (int, float)) and not isinstance(v, bool) and math.isfinite(v) and lo <= v <= hi,
         f'{what} hors limites : {v!r}')
    return v


def lonlat(c):
    need(isinstance(c, list) and len(c) == 2, f'coordonnées : {c!r}')
    number(c[0], -180, 180, 'longitude')
    number(c[1], -90, 90, 'latitude')


def loads(data):
    def refuse(x):
        raise Bad(f'constante JSON interdite : {x}')
    return json.loads(data.decode('utf-8'), parse_constant=refuse)


# ---------------------------------------------------------------- JSON Schema : mots-clés employés par csbschema
KNOWN = {'$schema', '$id', 'title', 'description', 'definitions', 'type', 'required', 'properties', 'enum', 'pattern',
         'items', 'minItems', 'maxItems', 'minimum', 'oneOf', '$ref'}
TYPES = {'object': dict, 'array': list, 'string': str, 'boolean': bool, 'null': type(None)}


def is_type(v, t):
    if t in ('number', 'integer'):
        return isinstance(v, (int, float)) and not isinstance(v, bool) and (t == 'number' or v == int(v))
    return isinstance(v, TYPES[t])


def schema_errors(v, s, root, where='$'):
    unknown = set(s) - KNOWN
    need(not unknown, f'mot-clé de schéma inconnu : {unknown}')  # jamais ignoré en silence
    out = []
    if '$ref' in s:
        node = root
        for k in s['$ref'].removeprefix('#/').split('/'):
            node = node[k]
        out += schema_errors(v, node, root, where)
    if 'type' in s:
        types = s['type'] if isinstance(s['type'], list) else [s['type']]
        if not any(is_type(v, t) for t in types):
            return out + [f'{where} : type {types} attendu']
    if 'enum' in s and v not in s['enum']:
        out.append(f'{where} : {v!r} hors de {s["enum"]}')
    if 'pattern' in s and isinstance(v, str) and not re.search(s['pattern'], v):
        out.append(f'{where} : {v!r} ne suit pas {s["pattern"]}')
    if 'minimum' in s and is_type(v, 'number') and v < s['minimum']:
        out.append(f'{where} : {v} < {s["minimum"]}')
    if isinstance(v, dict):
        out += [f'{where} : « {k} » manquant' for k in s.get('required', []) if k not in v]
        for k, sub in s.get('properties', {}).items():
            if k in v:
                out += schema_errors(v[k], sub, root, f'{where}.{k}')
    if isinstance(v, list):
        if len(v) < s.get('minItems', 0) or len(v) > s.get('maxItems', len(v)):
            out.append(f'{where} : {len(v)} éléments')
        if 'items' in s:
            for i, x in enumerate(v):
                out += schema_errors(x, s['items'], root, f'{where}[{i}]')
                if len(out) > 20:
                    break
    if 'oneOf' in s:
        tries = [schema_errors(v, x, root, where) for x in s['oneOf']]
        if sum(not t for t in tries) != 1:
            out.append(f'{where} : aucune forme (ou plusieurs) de oneOf : {min(tries, key=len)[:2]}')
    return out


def check_schema(v, name):
    schema = json.loads((SCHEMAS / name).read_text(encoding='utf-8'))
    errors = schema_errors(v, schema, schema)
    need(not errors, 'schéma CSB : ' + ' ; '.join(errors[:5]))


# ---------------------------------------------------------------- un contrôle par produit : (octets, simulé) → texte
def check_csv(data, sim):
    rows = list(csv.reader(data.decode('utf-8').splitlines()))
    need(rows and rows[0] == CSV_HEADER, 'colonnes différentes de celles du journal')
    need(len(rows) > 1, 'aucune sonde')
    last, refs, marks = None, set(), set()
    for n, x in enumerate(rows[1:], 2):
        need(len(x) == len(CSV_HEADER), f'ligne {n} : {len(x)} colonnes')
        d = dict(zip(CSV_HEADER, x))
        t = when(d['time_utc'])
        need(last is None or t >= last, f'ligne {n} : temps décroissant')
        last = t
        number(float(d['lat']), -90, 90, f'ligne {n} : lat')
        number(float(d['lon']), -180, 180, f'ligne {n} : lon')
        number(float(d['z_m']), -500, 12000, f'ligne {n} : z_m')
        need(d['quality'] in QUALITY, f'ligne {n} : quality {d["quality"]!r}')
        need(d['simulated'] in '01' and d['dead_reckoning'] in '01', f'ligne {n} : drapeaux')
        for k in ('tvu_m', 'thu_m'):
            if d[k]:
                number(float(d[k]), 0, 1e5, f'ligne {n} : {k}')
        for k in ('fix', 'stream', 'chan', 'f_khz'):
            need(d[k] == '' or d[k].isdigit(), f'ligne {n} : {k}')
        refs.add(d['zref'])
        marks.add(d['simulated'])
    need(len(refs) == 1 and '' not in refs, f'référence des profondeurs : {refs}')
    need(('1' in marks) == sim, 'colonne simulated et nom du fichier en désaccord')
    return f'{len(rows) - 1} sondes, référence {refs.pop()}'


def check_gpx(data, sim):
    need(b'<!DOCTYPE' not in data and b'<!ENTITY' not in data, 'DOCTYPE interdit')
    g = ET.fromstring(data)
    need(g.tag == GPX + 'gpx' and g.get('version') == '1.1', 'pas un GPX 1.1')
    pts = g.findall(GPX + 'wpt')
    need(pts, 'aucun contact')
    marked = 0
    for p in pts:
        lonlat([float(p.get('lon')), float(p.get('lat'))])
        when(p.findtext(GPX + 'time'))
        need(p.findtext(GPX + 'name') and p.findtext(GPX + 'type'), 'nom ou type absent')
        need([e.tag.removeprefix(GPX) for e in p] in (['time', 'name', 'desc', 'type'], ['time', 'name', 'type']),
             'ordre des éléments (schéma GPX)')
        s = p.findtext(GPX + 'name').startswith('SIMULATION ')
        need(s == ((p.findtext(GPX + 'desc') or '').endswith('SIMULATION')), 'marque SIMULATION')
        marked += s
    need((marked > 0) == sim, 'contacts simulés et nom du fichier en désaccord')
    return f'{len(pts)} contacts'


def crosses(a, b, c, d):
    def side(p, q, r):
        return (q[0] - p[0]) * (r[1] - p[1]) - (q[1] - p[1]) * (r[0] - p[0])
    return side(a, b, c) * side(a, b, d) < 0 and side(c, d, a) * side(c, d, b) < 0


def check_ring(r):
    need(len(r) >= 4 and r[0] == r[-1], 'anneau non fermé')
    for c in r:
        lonlat(c)
    x0, y0 = r[0]
    area = sum((a[0] - x0) * (b[1] - y0) - (b[0] - x0) * (a[1] - y0) for a, b in zip(r, r[1:]))
    need(area > 0, 'anneau dans le sens horaire (RFC 7946)')
    seg = list(zip(r, r[1:]))
    need(not any(crosses(*seg[i], *seg[j]) for i in range(len(seg)) for j in range(i + 1, len(seg))),
         'anneau qui se croise')


def check_contacts(data, sim):
    j = loads(data)
    need(j.get('type') == 'FeatureCollection' and j.get('features'), 'pas une FeatureCollection')
    need('crs' not in j, 'crs interdit (RFC 7946 : WGS84)')
    points, outlines = {}, {}
    for f in j['features']:
        p, g = f['properties'], f['geometry']
        need(f['type'] == 'Feature' and set(p) == CONTACT_KEYS, f'champs : {sorted(p)}')
        need(p['kind'] in KINDS and p['id'] and p['session'], 'kind, id ou session')
        when(p['time_utc'])
        for k in ('length_m', 'width_m', 'height_m'):
            if p[k] is not None:
                number(p[k], 0, 1000, k)
        need(p['label'].startswith('SIMULATION ') == p['simulated'], 'marque SIMULATION')
        need((p['part'], g['type']) in (('point', 'Point'), ('outline', 'Polygon')), 'part et géométrie')
        where = points if p['part'] == 'point' else outlines
        need(p['id'] not in where, f'contact en double : {p["id"]}')
        where[p['id']] = {k: v for k, v in p.items() if k != 'part'}
        if p['part'] == 'point':
            lonlat(g['coordinates'])
        else:
            need(len(g['coordinates']) == 1, 'un seul anneau attendu')
            check_ring(g['coordinates'][0])
    for k, v in outlines.items():
        need(points.get(k) == v, f'contour sans son point, ou champs différents : {k}')
    need(any(p['simulated'] for p in points.values()) == sim == j['simulated'], 'simulated et nom en désaccord')
    return f'{len(points)} contacts, {len(outlines)} contours'


def check_recipes(data, sim):
    j = loads(data)
    need(j.get('format') == 'hydrobridge-recipes/1', 'format')
    need(j['session'] and (j['soundings'] or j['sonar']), 'session ou recettes absentes')

    def walk(v, where):
        if isinstance(v, dict):
            for k, x in v.items():
                need(k not in {'path', 'token', 'token_set', 'address', 'device', 'port', 'interface', 'data_dir',
                               'install_id', 'host_id', 'csb', 'email'}, f'{where}.{k} ne doit pas sortir')
                walk(x, f'{where}.{k}')
        elif isinstance(v, list):
            for i, x in enumerate(v):
                walk(x, f'{where}[{i}]')
        elif isinstance(v, str):
            need(not re.match(r'([A-Za-z]:[\\/]|/|\\\\)', v), f'{where} : chemin de la machine')
            need(not re.search(r'(UDP|TCP):|\b\d{1,3}(\.\d{1,3}){3}\b', v), f'{where} : adresse de connexion')
    walk(j, '$')
    for x in j['soundings']:
        need(x['recipe'] and x['depth_reference'] and x['streams'], f'{x["file"]} : recette, référence ou capteurs')
    marks = [x['simulated'] for x in j['soundings'] + j['sonar']]
    need(any(marks) == sim == j['simulated'], 'simulated et nom en désaccord')
    return f'{len(j["soundings"])} journaux de sondes, {len(j["sonar"])} journaux sonar'


def check_tif(data, sim):
    need(data[:4] == b'II*\0', 'pas un TIFF petit-boutiste')
    at, = struct.unpack_from('<I', data, 4)
    n, = struct.unpack_from('<H', data, at)
    tags = {}
    for k in range(n):
        tag, typ, count, val = struct.unpack_from('<HHII', data, at + 2 + 12 * k)
        tags[tag] = (typ, count, val, at + 2 + 12 * k + 8)
    need({256, 257, 33550, 33922, 34735} <= set(tags), 'géoréférence absente')
    _, count, off, _ = tags[34735]
    keys = struct.unpack_from(f'<{count}H', data, off)
    geo = {keys[i]: keys[i + 3] for i in range(4, count, 4)}
    need(geo.get(1024) == 2 and geo.get(2048) == 4326, 'pas en WGS84 géographique')
    tie = struct.unpack_from('<6d', data, tags[33922][2])
    lonlat([tie[3], tie[4]])
    size = [struct.unpack_from('<I' if tags[t][0] == 4 else '<H', data, tags[t][3])[0] for t in (256, 257)]
    return f'{size[0]} × {size[1]} pixels, WGS84'


def check_classes(data, sim):
    lines = data.decode('utf-8-sig').splitlines()
    notes = [x for x in lines if x.startswith('#')]
    need(('# SIMULATION' in notes) == sim, 'SIMULATION et nom du fichier en désaccord')
    need(any(x in ' '.join(notes) for x in ('non vérifiées', 'not verified', 'не проверены')), 'phrase de prudence absente')
    rows = list(csv.reader(lines[len(notes):]))
    need(rows[0] == ['class', 'name', 'level_db', 'area_m2'], 'colonnes')
    n = len(rows) - 2
    need(2 <= n <= 6 and [r[0] for r in rows[1:]] == [str(k + 1) for k in range(n)] + ['255'], 'numéros des classes')
    levels = [number(float(r[2]), -100, 100, 'level_db') for r in rows[1:-1]]
    need(levels == sorted(levels), 'classes hors ordre')
    for r in rows[1:]:
        need(len(r) == 4 and r[1] and float(r[3]) >= 0, 'nom ou surface')
    return f'{n} classes'


def check_csb_meta(m, sim):
    node, plat = m['trustedNode'], m['platform']
    need(node['dataLicense'] == 'CC0 1.0' and node['providerLogger'] == 'HydroBridge', 'licence ou logiciel')
    need(node['verticalReferenceOfDepth'] == 'Waterline', 'référence des profondeurs')
    marked = node['uniqueVesselID'] == SIM_ID
    need(marked == sim, 'identifiant du bateau et nom du fichier en désaccord')
    need((SIM_COMMENT in plat.get('contributorComments', '')) == sim, 'commentaire SIMULATED DATA')
    if sim:
        need(node['providerEmail'].endswith('@example.org') and node['providerOrganizationName'] == 'SIMULATION' and
             not {'name', 'IDType', 'IDNumber'} & set(plat), 'identité réelle dans un fichier simulé')


def check_csb(data, sim):
    j = loads(data)
    check_schema(j, 'CSB-schema-3_1_0-2024-04.json')
    check_csb_meta(j['properties'], sim)
    need(j['crs']['properties']['name'] == 'EPSG:4326' and j['features'], 'crs ou sondes')
    last = None
    for f in j['features']:
        lonlat(f['geometry']['coordinates'])
        number(f['properties']['depth'], 0, 12000, 'depth')
        t = when(f['properties']['time'])
        need(last is None or t >= last, 'temps décroissant')
        last = t
    return f'{len(j["features"])} sondes, schéma 3.1.0'


def check_csb_csv(data, sim, meta):
    m = loads(meta)
    check_schema(m, 'XYZ-CSB-schema-3_1_0-2024-04.json')
    check_csb_meta(m, sim)
    rows = list(csv.reader(data.decode('utf-8').splitlines()))
    need(rows[0] == ['LON', 'LAT', 'DEPTH', 'TIME'] and len(rows) > 1, 'entête ou sondes')
    for x in rows[1:]:
        lonlat([float(x[0]), float(x[1])])
        need(min(len(v.split('.')[1]) for v in x[:2]) >= 6, 'moins de 6 décimales')
        number(float(x[2]), 0, 12000, 'DEPTH')
        when(x[3])
    return f'{len(rows) - 1} sondes, schéma 3.1.0 (métadonnées)'


def kind_of(name):
    stem, dot, ext = name.rpartition('.')
    base = re.sub(r'_SIMULATION$', '', stem)
    base = re.sub(r'_(debut|\d{8}T\d{6})-(fin|\d{8}T\d{6})$', '', base)
    for tail, e, kind in (('sondes', 'csv', 'csv'), ('contacts', 'gpx', 'gpx'), ('contacts', 'geojson', 'geojson'),
                          ('recettes', 'json', 'recipes'), ('mosaique', 'tif', 'tif'), ('csb', 'geojson', 'csb'),
                          ('csb', 'csv', 'csbcsv'),
                          ('classes', 'tif', 'tif'), ('classes', 'csv', 'classes'), ('csb', 'json', 'meta')):
        if ext == e and (base == tail or base.endswith('_' + tail)):
            return kind
    return None


CHECKS = {'csv': check_csv, 'gpx': check_gpx, 'geojson': check_contacts, 'recipes': check_recipes, 'tif': check_tif,
          'csb': check_csb, 'classes': check_classes}


def check_file(path):
    kind = kind_of(path.name)
    sim = path.stem.endswith('_SIMULATION')
    if kind == 'csbcsv':
        return check_csb_csv(path.read_bytes(), sim, path.with_suffix('.json').read_bytes())
    return CHECKS[kind](path.read_bytes(), sim)


# ---------------------------------------------------------------- l'outil voit-il les fautes ?
def selftest(paths):
    """Abîme des copies en mémoire des fichiers relus : chaque faute doit être refusée."""
    def edit(f):
        def g(data):
            j = json.loads(data)
            f(j)
            return json.dumps(j).encode()
        return g

    def ring(j):
        return next(f for f in j['features'] if f['geometry']['type'] == 'Polygon')['geometry']['coordinates'][0]
    faults = {
        'csv': [lambda d: d.replace(b'z_m', b'z_ft', 1), lambda d: d.replace(b'Z,', b'+01:00,', 1),
                lambda d: d.replace(b',1,0,', b',0,0,').replace(b',1,1,', b',0,1,')],
        'geojson': [edit(lambda j: ring(j).pop()), edit(lambda j: ring(j).reverse()),
                    edit(lambda j: j['features'][0]['geometry']['coordinates'].reverse() or
                         j['features'][0]['geometry']['coordinates'].__setitem__(1, 95)),
                    edit(lambda j: j['features'][0]['properties'].pop('session'))],
        'gpx': [lambda d: d.replace(b'<time>', b'<time>x', 1), lambda d: d.replace(b'SIMULATION ', b'', 1)],
        'recipes': [edit(lambda j: j.update(path='x')), edit(lambda j: j.update(name='C:\\Users\\x')),
                    edit(lambda j: j.update(name='UDP:10.0.0.2:1457'))],
        'tif': [lambda d: d[:4] + struct.pack('<I', 8) + b'\0' * (len(d) - 8)],
        'classes': [lambda d: d.replace(b'# SIMULATION\r\n', b'', 1), lambda d: d.replace(b'\r\n255,', b'\r\n7,', 1),
                    lambda d: d.replace(b'level_db', b'level', 1)],
        'csb': [edit(lambda j: j['properties']['trustedNode'].pop('providerEmail')),
                edit(lambda j: j['properties']['trustedNode'].update(dataLicense='CC BY 4.0')),
                edit(lambda j: j['properties']['trustedNode'].update(uniqueVesselID='X-1')),
                edit(lambda j: j['properties']['platform'].update(length=0)),
                edit(lambda j: j['properties'].update(processing=[])),
                edit(lambda j: j['features'][0]['properties'].update(depth='3')),
                edit(lambda j: j['features'][0]['properties'].update(time='2026-12-23 10:00:00'))],
    }
    missed, tried = 0, 0
    for path in paths:
        kind = kind_of(path.name)
        if kind not in faults or not path.stem.endswith('_SIMULATION'):
            continue
        for k, fault in enumerate(faults.pop(kind)):
            tried += 1
            try:
                CHECKS[kind](fault(path.read_bytes()), True)
            except (Bad, ValueError, KeyError, struct.error, ET.ParseError):
                continue
            print(f'FAUTE NON VUE : {kind}, n° {k + 1} ({path.name})')
            missed += 1
    print(f'fautes volontaires : {tried} essayées, {missed} non vue(s)')
    return missed + (0 if tried else 1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--expect', default='')
    ap.add_argument('--selftest', action='store_true')
    ap.add_argument('paths', nargs='+')
    a = ap.parse_args()
    files = []
    for p in map(pathlib.Path, a.paths):
        files += sorted(x for x in p.rglob('*') if x.is_file()) if p.is_dir() else [p]
    files = [f for f in files if kind_of(f.name) not in (None, 'meta')]
    bad = 0
    for f in files:
        try:
            print(f'conforme : {f.name} ({check_file(f)})')
        except (Bad, ValueError, KeyError, TypeError, IndexError, OSError, struct.error, ET.ParseError) as e:
            print(f'REFUSÉ : {f.name} : {type(e).__name__ if not isinstance(e, Bad) else ""} {e}')
            bad += 1
    missing = set(filter(None, a.expect.split(','))) - {kind_of(f.name) for f in files}
    if missing or not files:
        print(f'produits absents : {sorted(missing) or "aucun fichier"}')
        bad += 1
    if a.selftest:
        bad += selftest(files)
    print(f'{len(files)} fichiers relus, {bad} erreur(s)')
    return 1 if bad else 0


if __name__ == '__main__':
    for s in (sys.stdout, sys.stderr):
        s.reconfigure(encoding='utf-8', errors='replace')
    sys.exit(main())
