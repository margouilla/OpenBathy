# HS-4 — front montant du 2ᵉ écho dans HydroSim (fait)

**Fait le 2026-12-24** par l'auteur (HydroSim 0.9.17). Trouvé en jugeant `e2` (T19d, A-VALIDER Q68). Suite ici, le même
jour : données de T14f, T19c et T19d refaites ; les autres jeux sont inchangés (contrôlés par `--check`).

- **Avant HS-4**, `e2` du Ping 1D semblait croître avec la dureté du fond : c'était dû au départ trop précoce du 2ᵉ écho.
- **Après**, avec des échantillons de 17,5 cm, `e2` ne suit plus la dureté, **même sans bruit** : l'écho d'un fond dur est
  plus fort mais plus court, et le front montant (2 échantillons) en cache le début. Avec des échantillons de 2 à 5 cm
  (écrans), il croît encore d'environ 2 dB jusqu'à une dureté de 0,8 (calcul sans bruit).
- `PingBottom` : 2ᵉ écho mesuré sur au moins 4 échantillons. Valeurs nulles : 51 sur 4 628 sans cette règle, 0 avec ;
  écart médian au modèle −1,2 dB.
- **Pour T19i** : ne pas donner à `e2` d'un Ping 1D à grande portée un poids dans les classes sans l'avoir mesuré.

Texte de la demande :

```text
Demande HS-4 d'OpenBathy (réalisme du 2e écho) : hydrosim/encoders/sl2.py, SonarSynth.ping.

Le 2e écho commence à pleine amplitude dès x2 >= -edge (edge = max(0,02 m, 2 échantillons)), donc jusqu'à
2 échantillons avant 2 x fond (35 cm pour un Ping 1D de 200 points sur 35 m). Lui donner le même front montant
que le 1er écho :

    rise2 = 1.0 / (1.0 + math.exp(-x2 / (edge * 0.3)))
    a += ECHO2_RATIO * a_bot * rise2 * math.exp(-max(0.0, x2) / (ECHO2_DECAY_FACTOR * tau))

Niveau, décroissance et tirages aléatoires inchangés. Les octets des profils changent là où le 2e écho est dans
l'échelle : mettre à jour les références de non-régression, le journal et la spécification.
Essai : profil de 200 points sur 35 m, fond à 15 m ; moyenne sur plusieurs pings : mi-hauteur du 2e écho à
2 x fond, à un échantillon près.
```
