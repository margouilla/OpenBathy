# OpenBathy - BathyView : avis de licence du code tiers inclus dans le plugin (A-VALIDER Q18)
# Copyright (C) 2026 Marcaurelio Franzetti - GPL-2.0-or-later
#
# Écrit ${PD_NOTICES} (third-party-licenses.txt) à partir des fichiers de licence de deps/ et de l'avis MIT gardé en
# tête de src/core/Delaunator.hpp : aucun texte recopié à tenir à jour. Le fichier accompagne le plugin dans le paquet
# (PdPackage.cmake) et à l'installation.
#   miniz 3.1.2 (MIT)          deps/miniz-3.1.2/LICENSE
#   CivetWeb 1.16 (MIT)        deps/civetweb-1.16/LICENSE.md (section « Civetweb License » : seule partie incluse)
#   delaunator-cpp (MIT)       avis en tête de src/core/Delaunator.hpp
#   SQLite 3.38.2, SDK LZMA 26.06 : domaine public (mention seulement)

set(_deps ${OPENBATHY_ROOT}/deps)
file(READ ${_deps}/miniz-3.1.2/LICENSE _miniz)
file(READ ${_deps}/civetweb-1.16/LICENSE.md _civet_all)
# section de CivetWeb : du titre « Civetweb License » au titre suivant (« ----- » de la section d'après)
string(FIND "${_civet_all}" "Civetweb License" _a)
if(_a LESS 0)
  message(FATAL_ERROR "PdNotices : section « Civetweb License » introuvable dans deps/civetweb-1.16/LICENSE.md")
endif()
string(SUBSTRING "${_civet_all}" ${_a} -1 _civet_rest)
string(FIND "${_civet_rest}" "\n\n\n" _b)
if(_b GREATER 0)
  string(SUBSTRING "${_civet_rest}" 0 ${_b} _civet)
else()
  set(_civet "${_civet_rest}")
endif()
string(REPLACE "> " "" _civet "${_civet}")
string(REPLACE ">\n" "\n" _civet "${_civet}")
# avis MIT de delaunator-cpp : de « MIT License » à « SOFTWARE. », sans les « // »
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/src/core/Delaunator.hpp _dl_all)
string(FIND "${_dl_all}" "// MIT License" _c)
string(FIND "${_dl_all}" "// SOFTWARE." _d)
if(_c LESS 0 OR _d LESS _c)
  message(FATAL_ERROR "PdNotices : avis MIT introuvable en tête de src/core/Delaunator.hpp")
endif()
math(EXPR _len "${_d} - ${_c} + 12")
string(SUBSTRING "${_dl_all}" ${_c} ${_len} _dl)
string(REGEX REPLACE "(^|\n)// ?" "\\1" _dl "${_dl}")

file(WRITE ${PD_NOTICES}
"BathyView - third-party software / code tiers
==============================================

BathyView is free software under the GNU General Public License v2 or later (license.txt).
It includes the following third-party code, under the licenses below.
BathyView est un logiciel libre sous licence GNU GPL v2 ou ultérieure (license.txt).
Il contient le code tiers suivant, sous les licences ci-dessous.

------------------------------------------------------------------------------
miniz 3.1.2 - https://github.com/richgel999/miniz (MIT)
------------------------------------------------------------------------------
${_miniz}
------------------------------------------------------------------------------
CivetWeb 1.16 - https://github.com/civetweb/civetweb (MIT)
------------------------------------------------------------------------------
${_civet}

------------------------------------------------------------------------------
delaunator-cpp - https://github.com/delfrrr/delaunator-cpp (MIT), with corrections
------------------------------------------------------------------------------
${_dl}

------------------------------------------------------------------------------
Public domain / domaine public
------------------------------------------------------------------------------
SQLite 3.38.2 - https://www.sqlite.org/copyright.html
LZMA SDK 26.06 (7-Zip, Igor Pavlov) - https://www.7-zip.org/sdk.html
")
