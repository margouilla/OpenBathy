# `util` : comparaison de la décompression avant de retirer l'ancien code (D13)

Rapport d'essai du 2026-11-27, demandé par la discussion « OpenCPN/Général » (D13) : avant que miniz remplace le
décodeur deflate maison de PersonalDepth, comparer les résultats. Comparaison faite hors dépôt (programmes
jetables liant les deux implémentations), sous Linux x86_64 (GCC 13), avec des données **simulées** seulement.

Implémentations comparées :
- **ancien** : `PersonalDepth_pi/src/core/Inflate.cpp` (`pd::ZlibInflate`, décodeur canonique à la manière de
  `puff.c`) et `Archive.cpp` (archive lue en entier en mémoire ; zip par miniz « tinfl » de PersonalDepth, 7z
  par le SDK LZMA 26.06) ;
- **nouveau** : `bathycore::util` `ZlibInflate` (miniz 3.1.2 de `deps/`) et `Archive` (lecture en flux par
  `FileOpen`, ZIP64).

## 1. Flux zlib

| Corpus | Flux | Mêmes octets | Refusés par les deux | Ancien seul | miniz seul |
|---|---:|---:|---:|---:|---:|
| zlib de Python : 8 jeux (vide, texte, aléatoire, zéros, grilles int16 / float32…), niveaux 0–9, 5 stratégies, fenêtres 2⁹ / 2¹² / 2¹⁵, flux en plusieurs blocs, données après la fin | 1 232 | 1 232 | 0 | 0 | 0 |
| compression miniz (`ZlibCompress`), niveaux 0–10 | 77 | 77 | 0 | 0 | 0 |
| flux abîmés (bit inversé, octet changé, troncature, octet inséré) | 18 464 | 10 197 | 8 204 | 1 | 62 |

**Sur tous les flux valides, le résultat est identique octet pour octet.** Les écarts ne portent que sur des
flux déjà abîmés, où les deux décodeurs rendent de toute façon des données fausses (l'adler32 n'est pas contrôlé
dans le mode par défaut, comme avant) :
- miniz est moins strict que l'ancien sur les symboles invalides : il accepte par exemple les codes de longueur
  réservés **286 et 287** des blocs à codes fixes, que l'ancien refuse comme la RFC 1951 (vérifié sur un flux
  construit exprès). La plupart des 62 cas « miniz seul » sont des flux en stratégie `Z_FIXED` ;
- 1 cas inverse (accepté par l'ancien seul).

Deux défauts de miniz trouvés et neutralisés dans `Zlib.cpp`, sans toucher à `deps/` :
1. sans `TINFL_FLAG_HAS_MORE_INPUT`, tinfl complète une entrée épuisée par des zéros : un flux tronqué pouvait
   être « terminé » par ces zéros. Le drapeau est toujours mis : un flux qui demande plus d'octets qu'il n'en a
   est refusé (comme l'ancien) ;
2. une table de Huffman dégénérée (code de longueur nulle) fait produire tinfl **sans fin** (12 octets suffisent ;
   mémoire épuisée). Plafond : 1 032 octets de sortie par octet d'entrée, le maximum de deflate ; aucun flux
   valide ne l'atteint. Ce flux de 12 octets est dans les essais (`test_util`).

## 2. Archives

23 archives (zip : stockée, deflate 1 / 6 / 9, ZIP64 forcé, commentaire de 60 000 octets, noms dangereux,
bzip2 et LZMA non pris en charge, descripteur de données, 70 000 entrées ; 7z : copie, LZMA, LZMA2, LZMA2
multi-fil, BCJ, BCJ2, Delta, non solide, entête non compressé, `-mx1`, `-mx9`, chiffrée) et 132 copies abîmées
(troncatures, bits inversés). Pour chacune : liste, extraction complète, extraction sans sous-dossiers,
extraction filtrée ; comparaison des messages, des fichiers écrits et de leur contenu (SHA-256).

| Archives | Identiques (liste, messages, fichiers) | Différentes |
|---:|---:|---:|
| 155 | 154 | 1 |

Seule différence : l'archive de **70 000 entrées** (fin de répertoire ZIP64), refusée par l'ancien (« Archive
zip de plus de 4 Go (zip64) non prise en charge »), lue par le nouveau. Ce message n'existe plus. Sur les
archives abîmées, mêmes erreurs et mêmes fichiers laissés (le nouveau efface le fichier en cours s'il échoue,
ce qui revient au comportement de l'ancien, qui n'écrivait qu'après une décompression réussie).

## 3. Suite

- PersonalDepth retire `Inflate.cpp`, `Archive.cpp` et sa copie de miniz / LZMA quand il passe sur
  `bathycore::util` (une seule implémentation) ; ses propres essais doivent passer inchangés.
- **v0.2.0** (décision de Général, 2026-11-28) : l'adler32 des flux zlib (`checkAdler = true`) et le CRC-32 des
  entrées zip (`checkCrc = true`) sont **contrôlés par défaut** ; un fichier abîmé est refusé au lieu de donner
  des données fausses. L'option sans contrôle (`false`) garde le comportement comparé ci-dessus. Les flux et
  archives **valides** donnent toujours les mêmes octets ; seuls les flux abîmés de la ligne « flux abîmés »
  sont désormais refusés en plus grand nombre.
