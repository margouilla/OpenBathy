# HS-5 — texture du fond et gain de l'écran dans HydroSim (demande)

**Faite le 2026-12-25** (HydroSim 0.9.18, set `essai_texture_fond.json`) ; mesures : [`T19i-etude.md`](T19i-etude.md) § 8.
Reste à confirmer sur un appareil réel : la loi du gain de l'écran (20 log).

**Demandée le 2026-12-24** (T19i, A-VALIDER Q73 b). Utile, mais pas bloquante : les classes tirées du **niveau** du latéral
s'essaient sans elle. Sans elle, le poids de la **texture** ne peut pas être mesuré et reste nul.

- **Constat** : dans HydroSim 0.9.17, le chatoiement du latéral est le même tirage pour tous les fonds. La seule différence
  de texture mesurée vient du bruit de fond, plus visible sur la vase ([`T19i-etude.md`](T19i-etude.md) § 3).
- **Limite** : les valeurs demandées sont des hypothèses. Un bon résultat prouvera que le calcul marche, pas que de vrais
  fonds se séparent aussi bien.

Texte de la demande :

```text
Demande HS-5 d'OpenBathy (texture du fond du sonar latéral, gain de l'écran). Les deux sont en option et absents par
défaut : sans eux, octets des profils, tirages et références de non-régression inchangés.

1) environment.seabed.texture : {"enabled": true, et par classe les valeurs ci-dessous, modifiables}
   Variation en dB ajoutée à bs45_db pour le sonar latéral seulement (world.sidescan : .sl2, .sl3, Humminbird, Garmin,
   XTF, JSF, Omniscan), calculée AVANT lambert_db. Elle est fixée au sol (fonction de nord, est et de la graine) : deux
   passages, deux caps ou deux sonars voient la même texture au même endroit. Moyenne nulle en dB sur 20 x 20 m, pour ne
   pas changer le niveau de la classe.
     mud    : variation lente, écart-type 0,5 dB, longueur 10 m
     sand   : rides, sinusoïde de longueur d'onde 1,5 m, amplitude 3 dB, direction réglable, un peu irrégulière
     gravel : grain, écart-type 2,5 dB, longueur 0,5 m
     rock   : blocs, écart-type 5 dB, longueur 2 m
   Le profil de sidescan a 300 points par bord (13 cm à 40 m) : suffisant pour ces longueurs.
   Le niveau et la texture doivent se régler séparément (ex. sable et gravier au même niveau, textures différentes).

2) Gain de l'écran, sur l'appareil : "display_gain": [{"t": 60, "gain_db": 4.0}, ...] (paliers dans le temps)
   Appliqué à toutes les voies du journal, bruit compris, avant l'écrêtage à 255. Le gain réel de chaque ping est écrit
   dans la vérité (colonne gain_db de truth_seabed.csv).

3) Un set d'essai : 4 bandes de 120 m (vase, sable, gravier, roche), fond plat à 12 m, 2 lignes à 25 m d'écart et 1 ligne
   en travers, voies primaire et latérale (40 m), truth_seabed activée.

Essais : sans les options, --check et non-régression identiques ; avec texture, niveau moyen de chaque classe inchangé à
0,3 dB près ; même texture au même point sur deux lignes de caps opposés.
```
