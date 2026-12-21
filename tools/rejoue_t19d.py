#!/usr/bin/env python3
# OpenBathy - outils : rejoue les flux SIMULÉS de T19d vers HydroBridge (essai à l'œil de l'échogramme en direct)
# Copyright (C) 2026 Marcaurelio Franzetti
# SPDX-License-Identifier: GPL-2.0-or-later
"""Envoie les écritures de tests/libs/data/sonar/t19d (données SIMULÉES de HydroSim) à leur rythme, comme HydroSim :
NMEA 0183 en UDP, Ping 1D en UDP, Omniscan 450 SS en TCP (HydroBridge se connecte, comme à HydroSim).

Usage : rejoue_t19d.py [--data <dossier t19d>] [--hote 127.0.0.1] [--nmea 10110] [--ping1d 9090] [--omniscan 51200]
                       [--vitesse 1]
Les trames de démarrage (t = 0) partent dès que HydroBridge est connecté au port de l'Omniscan, puis la fenêtre du levé
gardée par tools/make_t19d_data.py (190 à 680 s : 8 min 10 s à la vitesse 1). Aucune donnée réelle ; rien n'est écrit.
"""
import argparse
import pathlib
import socket
import sys
import time

FILES = {'nmea0183_udp': 'simule_nmea_t19d.nmea', 'ping1d_udp': 'simule_ping1d_t19d.bin',
         'omniscan_tcp': 'simule_omniscan450_t19d.bin'}


def main():
    here = pathlib.Path(__file__).resolve().parent.parent
    ap = argparse.ArgumentParser()
    ap.add_argument('--data', default=str(here / 'tests' / 'libs' / 'data' / 'sonar' / 't19d'))
    ap.add_argument('--hote', default='127.0.0.1')
    ap.add_argument('--nmea', type=int, default=10110)
    ap.add_argument('--ping1d', type=int, default=9090)
    ap.add_argument('--omniscan', type=int, default=51200)
    ap.add_argument('--vitesse', type=float, default=1.0)
    a = ap.parse_args()
    if not a.vitesse > 0:
        sys.exit('--vitesse : nombre positif')
    data = pathlib.Path(a.data)
    blobs = {k: (data / v).read_bytes() for k, v in FILES.items()}
    writes = []
    for line in (data / 'index_t19d.tsv').read_text(encoding='utf-8').splitlines():
        if not line or line.startswith('#'):
            continue
        t, out, pos, size = line.split('\t')
        writes.append((float(t), out, int(pos), int(size)))
    start = min(w[0] for w in writes if w[0] >= 1)  # début de la fenêtre (après les trames de démarrage)

    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind((a.hote, a.omniscan))
    srv.listen(1)
    print(f'SIMULATION : attente de HydroBridge sur TCP {a.hote}:{a.omniscan} (Omniscan 450)…', flush=True)
    tcp, peer = srv.accept()
    print(f'HydroBridge connecté ({peer[0]}:{peer[1]}) ; NMEA vers UDP {a.nmea}, Ping 1D vers UDP {a.ping1d}',
          flush=True)
    udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    t0 = time.monotonic()
    sent = 0
    last = -1
    for t, out, pos, size in writes:
        at = 0.0 if t < 1 else (t - start + 0.5) / a.vitesse
        d = t0 + at - time.monotonic()
        if d > 0:
            time.sleep(d)
        b = blobs[out][pos:pos + size]
        if out == 'omniscan_tcp':
            tcp.sendall(b)
        else:
            udp.sendto(b, (a.hote, a.nmea if out == 'nmea0183_udp' else a.ping1d))
        sent += 1
        if int(t) // 10 != last and t >= start:
            last = int(t) // 10
            print(f'  levé {t:6.1f} s, {sent} écritures', flush=True)
    print(f'fin du levé simulé : {sent} écritures', flush=True)
    time.sleep(2)
    tcp.close()
    srv.close()


if __name__ == '__main__':
    main()
