# HS-4 — front montant du 2ᵉ écho dans HydroSim (en attente)

Décision de l'auteur (2026-12-24) : **à faire maintenant**, avant T19i, qui se sert de `e2` (le 2026-12-21, elle devait
attendre une autre demande). Code relu le 2026-12-24 dans HydroSim 0.9.16 : inchangé, texte toujours exact. Trouvé en jugeant `e2` (T19d, A-VALIDER Q68) ; non bloquant.

Texte à coller :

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

Ensuite, dans OpenBathy : refaire les données de T19d (`tools/make_t19d_data.py`), revérifier la valeur de `e2`
(`hydrobridge_open_sonar`), et contrôler les autres données tirées des profils simulés (`.sl2`, capture figée).
