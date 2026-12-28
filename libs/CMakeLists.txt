# OpenBathy - bibliothèques communes (libs/) : bathycore::util, model, net, c2, geo, sonar ; code tiers dans deps/ (D13),
# en cibles à part. Construit depuis le CMakeLists.txt de la racine (OPENBATHY_ROOT).
# Copyright (C) 2026 Marcaurelio Franzetti - GPL-2.0-or-later

# Réglages communs (architecture § 7), limités aux cibles de ce dossier
if(MSVC)
  # OpenCPN 5.14 livre une msvcp140.dll de 2017 : sans cette macro, std::mutex plante (D10, vérifié)
  add_compile_definitions(_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR NOMINMAX _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)
  add_compile_options(/utf-8 /W3)
elseif(UNIX)
  add_compile_definitions(_FILE_OFFSET_BITS=64)
  add_compile_options(-Wall -Wextra -Wno-psabi)
endif()

# ---- code tiers (deps/, D13) : copies sans modification, cibles à part, avertissements du code tiers seuls
# coupés, aucun symbole visible hors du plugin, pas de noms compatibles zlib, aucune ouverture de fichier
add_library(bathycore_deps_miniz STATIC ${OPENBATHY_ROOT}/deps/miniz-3.1.2/miniz.c)
target_include_directories(bathycore_deps_miniz SYSTEM PUBLIC ${OPENBATHY_ROOT}/deps/miniz-3.1.2)
target_compile_definitions(bathycore_deps_miniz PUBLIC
  MINIZ_NO_STDIO MINIZ_NO_TIME MINIZ_NO_ARCHIVE_APIS MINIZ_NO_ZLIB_COMPATIBLE_NAMES)

set(_lz ${OPENBATHY_ROOT}/deps/lzma-26.06)
add_library(bathycore_deps_lzma STATIC
  ${_lz}/7zAlloc.c ${_lz}/7zArcIn.c ${_lz}/7zBuf.c ${_lz}/7zCrc.c
  ${_lz}/7zCrcOpt.c ${_lz}/7zDec.c ${_lz}/7zStream.c ${_lz}/Bcj2.c
  ${_lz}/Bra.c ${_lz}/Bra86.c ${_lz}/BraIA64.c ${_lz}/CpuArch.c
  ${_lz}/Delta.c ${_lz}/Lzma2Dec.c ${_lz}/LzmaDec.c)
target_include_directories(bathycore_deps_lzma SYSTEM PUBLIC ${OPENBATHY_ROOT}/deps/lzma-26.06)

# CivetWeb 1.16 (MIT) : serveur et client WebSocket de bathycore::net. Sans TLS, sans CGI, sans aucun accès aux
# fichiers (NO_FILESYSTEMS : messages d'erreur et journal d'accès fournis par libs/net/src/civetweb_ext/) ;
# CIVETWEB_API vide : aucun symbole exporté
find_package(Threads REQUIRED)
add_library(bathycore_deps_civetweb STATIC ${OPENBATHY_ROOT}/deps/civetweb-1.16/src/civetweb.c)
target_include_directories(bathycore_deps_civetweb SYSTEM PUBLIC ${OPENBATHY_ROOT}/deps/civetweb-1.16/include)
target_include_directories(bathycore_deps_civetweb PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/net/src/civetweb_ext)
target_compile_definitions(bathycore_deps_civetweb PUBLIC CIVETWEB_API=)
target_compile_definitions(bathycore_deps_civetweb PRIVATE
  NO_SSL NO_CGI NO_FILES NO_FILESYSTEMS NO_CACHING USE_WEBSOCKET
  MG_EXTERNAL_FUNCTION_mg_cry_internal_impl MG_EXTERNAL_FUNCTION_log_access)
target_link_libraries(bathycore_deps_civetweb PUBLIC Threads::Threads)
if(WIN32)
  target_link_libraries(bathycore_deps_civetweb PUBLIC ws2_32)
endif()

foreach(_d bathycore_deps_miniz bathycore_deps_lzma bathycore_deps_civetweb)
  set_target_properties(${_d} PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
  if(MSVC)
    target_compile_options(${_d} PRIVATE /W0)
  else()
    target_compile_options(${_d} PRIVATE -w)
  endif()
endforeach()

# ---- util : ouverture de fichiers (chemins UTF-8, positions 64 bits), nombres, heures UTC, JSON (lecture, écriture), UUID, SHA-256, PNG indexé, décompression
# (zlib, archives zip / 7z) ; ne dépend que de deps/
add_library(bathycore_util STATIC
  util/include/bathycore/util/Archive.h
  util/include/bathycore/util/FileOpen.h
  util/include/bathycore/util/Json.h
  util/include/bathycore/util/JsonWriter.h
  util/include/bathycore/util/Number.h
  util/include/bathycore/util/Png.h
  util/include/bathycore/util/Sha256.h
  util/include/bathycore/util/Text.h
  util/include/bathycore/util/Time.h
  util/include/bathycore/util/Uuid.h
  util/include/bathycore/util/Zlib.h
  util/src/Archive.cpp
  util/src/FileOpen.cpp
  util/src/Json.cpp
  util/src/JsonWriter.cpp
  util/src/Number.cpp
  util/src/Png.cpp
  util/src/Sha256.cpp
  util/src/Text.cpp
  util/src/Time.cpp
  util/src/Uuid.cpp
  util/src/Zlib.cpp)
target_include_directories(bathycore_util PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/util/include)
target_link_libraries(bathycore_util PRIVATE bathycore_deps_miniz bathycore_deps_lzma)
set_target_properties(bathycore_util PROPERTIES POSITION_INDEPENDENT_CODE ON
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
add_library(bathycore::util ALIAS bathycore_util)

# ---- model : journal de session .hbj (contrat C2) ; dépend de util
add_library(bathycore_model STATIC
  model/include/bathycore/model/Hbj.h
  model/src/Hbj.cpp)
target_include_directories(bathycore_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/model/include)
target_link_libraries(bathycore_model PUBLIC bathycore::util)
set_target_properties(bathycore_model PROPERTIES POSITION_INDEPENDENT_CODE ON
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
add_library(bathycore::model ALIAS bathycore_model)

# ---- net : WebSocket (serveur, client) sur CivetWeb ; transport du contrat C2
add_library(bathycore_net STATIC
  net/include/bathycore/net/WebSocket.h
  net/src/WebSocket.cpp)
target_include_directories(bathycore_net PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/net/include)
target_link_libraries(bathycore_net PRIVATE bathycore_deps_civetweb)
target_link_libraries(bathycore_net PUBLIC Threads::Threads)
if(WIN32)
  target_link_libraries(bathycore_net PUBLIC ws2_32)
endif()
set_target_properties(bathycore_net PROPERTIES POSITION_INDEPENDENT_CODE ON
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
add_library(bathycore::net ALIAS bathycore_net)

# ---- geo : tuiles Web Mercator (reprises de BathyView, T14d), écriture et relecture GeoTIFF 8 bits en lon/lat WGS84,
#      découpage d'une image en tuiles du niveau natif (T14e) ; dépend de util
add_library(bathycore_geo STATIC
  geo/include/bathycore/geo/WebMerc.h
  geo/include/bathycore/geo/GeoTiffWriter.h
  geo/include/bathycore/geo/GeoTiffReader.h
  geo/include/bathycore/geo/RasterTiles.h
  geo/src/WebMerc.cpp
  geo/src/GeoTiffWriter.cpp
  geo/src/GeoTiffReader.cpp
  geo/src/RasterTiles.cpp)
target_include_directories(bathycore_geo PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/geo/include)
target_link_libraries(bathycore_geo PUBLIC bathycore::util)
set_target_properties(bathycore_geo PROPERTIES POSITION_INDEPENDENT_CODE ON
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
add_library(bathycore::geo ALIAS bathycore_geo)

# ---- c2 : messages du contrat C2 (protocole 2.0) et client du direct (BathyView, ligne de commande, essais) ;
#      contacts en GPX et en GeoJSON (HydroBridge et BathyView, T19h) ;
#      dépend de util, model, net, geo (tuiles des messages tiles, T14e)
add_library(bathycore_c2 STATIC
  c2/include/bathycore/c2/Messages.h
  c2/include/bathycore/c2/Client.h
  c2/src/Messages.cpp
  c2/include/bathycore/c2/SessionFetch.h
  c2/src/Client.cpp
  c2/src/SessionFetch.cpp
  c2/include/bathycore/c2/ContactExport.h
  c2/src/ContactExport.cpp)
target_include_directories(bathycore_c2 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/c2/include)
target_link_libraries(bathycore_c2 PUBLIC bathycore::util bathycore::model bathycore::net bathycore::geo)
set_target_properties(bathycore_c2 PROPERTIES POSITION_INDEPENDENT_CODE ON
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
add_library(bathycore::c2 ALIAS bathycore_c2)


# ---- sonar : journaux d'écran Lowrance / Simrad / B&G (.sl2, .sl3) : profondeurs, mosaïque de sonar latéral,
#      décalage sonde / antenne ; repris de BathyView à l'identique (T14a) ; lecteur unique SonarLog, ping par
#      ping (T14b) ; recalage de l'heure d'un journal sur la navigation GNSS, TimeAlign (T14c) ; navigation des pings
#      par interface (journal ou HydroBridge), bras de levier, image de la mosaïque (T14d) ; attributs de fond (T14f) ;
#      échogramme en relecture (T14g) ; mosaïque au fil des pings, égalisation causale (T19a) ; tuiles de la
#      mosaïque en direct (T19b) ; journaux Humminbird (.DAT / .SON / .IDX) et Garmin (.RSD) derrière le même
#      lecteur (T19f) ; protocole Ping de Blue Robotics, Ping 1D et Omniscan 450 (T19c) ; XTF et EdgeTech JSF (T19g) ;
#      dépend de util et geo
add_library(bathycore_sonar STATIC
  sonar/include/bathycore/sonar/SonarLog.h
  sonar/include/bathycore/sonar/LogDepths.h
  sonar/include/bathycore/sonar/Swath3D.h
  sonar/include/bathycore/sonar/SideScan.h
  sonar/include/bathycore/sonar/TimeAlign.h
  sonar/include/bathycore/sonar/Navigation.h
  sonar/include/bathycore/sonar/BottomAttributes.h
  sonar/include/bathycore/sonar/Echogram.h
  sonar/include/bathycore/sonar/LiveSideScan.h
  sonar/include/bathycore/sonar/LiveTiles.h
  sonar/include/bathycore/sonar/PingProtocol.h
  sonar/include/bathycore/sonar/Contact.h
  sonar/src/SideScanCore.h
  sonar/src/SonarLogFormats.h
  sonar/src/SonarLog.cpp
  sonar/src/SonarLogHumminbird.cpp
  sonar/src/SonarLogGarmin.cpp
  sonar/src/SonarLogXtf.cpp
  sonar/src/SonarLogJsf.cpp
  sonar/src/LogDepths.cpp
  sonar/src/Swath3D.cpp
  sonar/src/SideScan.cpp
  sonar/src/TimeAlign.cpp
  sonar/src/Navigation.cpp
  sonar/src/BottomAttributes.cpp
  sonar/src/Echogram.cpp
  sonar/src/SideScanCore.cpp
  sonar/src/LiveTiles.cpp
  sonar/src/LiveSideScan.cpp
  sonar/src/PingProtocol.cpp
  sonar/src/Contact.cpp
  sonar/src/TargetDetect.cpp
  sonar/include/bathycore/sonar/SeabedClasses.h
  sonar/src/SeabedClasses.cpp)
target_include_directories(bathycore_sonar PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/sonar/include)
target_link_libraries(bathycore_sonar PUBLIC bathycore::util bathycore::geo)
set_target_properties(bathycore_sonar PROPERTIES POSITION_INDEPENDENT_CODE ON
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
add_library(bathycore::sonar ALIAS bathycore_sonar)

# ---- essais
if(OPENBATHY_LIBS_TESTS)
  set(_t ${OPENBATHY_ROOT}/tests/libs)
  find_package(Python3 3.10 COMPONENTS Interpreter)
  add_executable(test_util ${_t}/test_util.cpp)
  target_link_libraries(test_util PRIVATE bathycore::util)
  target_compile_definitions(test_util PRIVATE BATHYCORE_TEST_DATA="${_t}/data")
  # --gros (fichier > 4 Gio) : lancé à part (build.ps1 -Gros, CI des plateformes 32 bits)
  add_test(NAME util COMMAND test_util --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_util)

  # cohabitation avec un autre plugin qui exporte miniz / zlib / LZMA (D13) : aucun symbole de deps/ visible
  add_library(test_plugin_a MODULE ${_t}/plugin/plugin_a.cpp)
  target_link_libraries(test_plugin_a PRIVATE bathycore::util bathycore::model)
  # compilé comme un vrai plugin (BathyView) : symboles cachés ; sinon Clang exporte les modèles instanciés dans
  # le plugin lui-même (ex. std::vector<bathycore::util::ArchiveEntry>), signalés par l'essai « exports »
  set_target_properties(test_plugin_a PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
  add_library(test_plugin_b MODULE ${_t}/plugin/plugin_b.c)
  add_executable(test_plugin_host ${_t}/plugin/host.cpp)
  target_link_libraries(test_plugin_host PRIVATE ${CMAKE_DL_LIBS})
  set(_bc_plugin_args $<TARGET_FILE:test_plugin_a> $<TARGET_FILE:test_plugin_b>
      ${_t}/data/archives/simule_deflate.zip
      ${_t}/data/archives/simule_lzma2.7z)
  find_package(ZLIB QUIET)
  if(ZLIB_FOUND)
    add_library(test_plugin_c MODULE ${_t}/plugin/plugin_c.c)
    target_link_libraries(test_plugin_c PRIVATE ZLIB::ZLIB)
    list(APPEND _bc_plugin_args $<TARGET_FILE:test_plugin_c>)
  endif()
  add_test(NAME plugins COMMAND test_plugin_host ${_bc_plugin_args})
  # export de symboles : le plugin A (util + model + deps/) n'exporte que bc_plugin_a_check
  if(Python3_Interpreter_FOUND)
    add_test(NAME exports COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/check_exports.py
             $<TARGET_FILE:test_plugin_a> --allow bc_plugin_a_check)
  endif()

  # contrat C2 : messages (aller-retour, refus) et client du direct face à un faux serveur (trou de seq, fetch,
  # resume, version incompatible, nouvelle session)
  add_executable(test_c2 ${_t}/test_c2.cpp)
  target_link_libraries(test_c2 PRIVATE bathycore::c2)
  add_test(NAME c2 COMMAND test_c2)
  set_tests_properties(c2 PROPERTIES TIMEOUT 300)

  add_executable(test_model ${_t}/test_model.cpp)
  target_link_libraries(test_model PRIVATE bathycore::model)
  target_compile_definitions(test_model PRIVATE BATHYCORE_TEST_DATA="${_t}/data")
  add_test(NAME model COMMAND test_model --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_model)

  # sonar : essais repris de BathyView, empreintes d'avant le déplacement (T14a), journaux HydroSim simulés
  add_executable(test_sonar ${_t}/test_sonar.cpp ${_t}/sonar_synth.h)
  target_link_libraries(test_sonar PRIVATE bathycore::sonar)
  target_compile_definitions(test_sonar PRIVATE BATHYCORE_TEST_DATA="${_t}/data")
  add_test(NAME sonar COMMAND test_sonar --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_sonar
    --t19f ${OPENBATHY_ROOT}/tests/hydrobridge/data)
  # T19a : mosaïque au fil des pings (journaux synthétiques et journal HydroSim SIMULÉ du set T14d)
  add_executable(test_sonar_live ${_t}/test_sonar_live.cpp ${_t}/sonar_synth.h)
  target_link_libraries(test_sonar_live PRIVATE bathycore::sonar)
  add_test(NAME sonar_live COMMAND test_sonar_live --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_sonar_live
    --hydrosim ${OPENBATHY_ROOT}/tests/hydrobridge/data/simule_hds_t14d.sl2)
  # T19g : journaux XTF et EdgeTech JSF SIMULÉS écrits par l'essai (champs, abîmés, mosaïque comparée au .sl2)
  add_executable(test_sonar_xtf ${_t}/test_sonar_xtf.cpp ${_t}/sonar_synth.h ${_t}/sonar_xtf_synth.h)
  target_link_libraries(test_sonar_xtf PRIVATE bathycore::sonar)
  add_test(NAME sonar_xtf COMMAND test_sonar_xtf --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_sonar_xtf)
  # T21 : sondes 3D des .sl3 (trames SIMULÉES par l'essai : coupées, incohérentes, bords, calage, montage)
  add_executable(test_sonar_swath ${_t}/test_sonar_swath.cpp ${_t}/sonar_synth.h ${_t}/sonar_swath_synth.h)
  target_link_libraries(test_sonar_swath PRIVATE bathycore::sonar)
  add_test(NAME sonar_swath COMMAND test_sonar_swath --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_sonar_swath)
  # T19c : protocole Ping (trames synthétiques abîmées, messages, pings ; copies HydroSim SIMULÉES comparées champ par
  # champ à l'encodeur et à la vérité de HydroSim, tools/make_t19c_data.py ; débit)
  add_executable(test_sonar_ping ${_t}/test_sonar_ping.cpp)
  target_link_libraries(test_sonar_ping PRIVATE bathycore::sonar)
  target_compile_definitions(test_sonar_ping PRIVATE BATHYCORE_TEST_DATA="${_t}/data")
  add_test(NAME sonar_ping COMMAND test_sonar_ping)
  # T19d, T19e : données d'essai SIMULÉES rangées (tests/libs/data/sonar/t19d, t19e) relues et comparées à leur
  # vérité, sans HydroSim (cloud, CI)
  add_executable(test_sonar_data ${_t}/test_sonar_data.cpp)
  target_link_libraries(test_sonar_data PRIVATE bathycore::sonar)
  add_test(NAME sonar_data_t19d COMMAND test_sonar_data --t19d ${_t}/data/sonar/t19d)
  add_test(NAME sonar_data_t19e COMMAND test_sonar_data --t19e ${_t}/data/sonar/t19e)
  # T19k : recherche d'objets (écho suivi d'une ombre), pings fabriqués et journaux SIMULÉS contre leur vérité
  add_executable(test_sonar_seabed ${_t}/test_sonar_seabed.cpp)  # T19i : classes de fond contre la vérité de HydroSim
  target_link_libraries(test_sonar_seabed PRIVATE bathycore::sonar)
  add_test(NAME sonar_seabed COMMAND test_sonar_seabed --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_sonar_seabed
    --data ${_t}/data/sonar/t19i --coarse ${OPENBATHY_ROOT}/tests/hydrobridge/data/simule_ecran_nmea.sl2)
  set_tests_properties(sonar_seabed PROPERTIES TIMEOUT 600)
  add_executable(test_sonar_targets ${_t}/test_sonar_targets.cpp)
  target_link_libraries(test_sonar_targets PRIVATE bathycore::sonar)
  add_test(NAME sonar_targets COMMAND test_sonar_targets --t19e ${_t}/data/sonar/t19e
    --t14d ${OPENBATHY_ROOT}/tests/hydrobridge/data)
  # geo : tuiles Web Mercator (valeurs de référence), GeoTIFF écrit relu octet par octet (T14d)
  add_executable(test_geo ${_t}/test_geo.cpp)
  target_link_libraries(test_geo PRIVATE bathycore::geo)
  add_test(NAME geo COMMAND test_geo --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_geo)
  # lecteur SonarLog comparé trame par trame à sllib (T14b) et aux lecteurs Humminbird / Garmin (T19f), XTF / JSF
  # (T19g) de HydroSim : avec le Python de HydroSim (qui a sllib), dossier
  # voisin du dépôt ou OPENBATHY_HYDROSIM ; HydroSim importé, jamais modifié ; essai absent sans HydroSim (CI)
  set(OPENBATHY_HYDROSIM "" CACHE PATH "Dossier de HydroSim (essai sonar_sllib, facultatif)")
  set(_hs "${OPENBATHY_HYDROSIM}")
  if(NOT _hs AND EXISTS "${OPENBATHY_ROOT}/../HydroSim/hydrosim/encoders/sonarlogs.py")
    get_filename_component(_hs "${OPENBATHY_ROOT}/../HydroSim" ABSOLUTE)
  endif()
  set(_hs_py "")
  if(_hs)
    # environnement du système de compilation seulement (sous WSL, le .venv Windows de /mnt/d est ignoré)
    if(WIN32)
      set(_py "${_hs}/.venv/Scripts/python.exe")
    else()
      set(_py "${_hs}/.venv/bin/python")
    endif()
    if(EXISTS "${_py}")
      set(_hs_py "${_py}")
    endif()
  endif()
  if(_hs_py)
    add_test(NAME sonar_sllib
      COMMAND ${_hs_py} -I -B ${OPENBATHY_ROOT}/tools/sonarlog_check.py --exe $<TARGET_FILE:test_sonar>
              --hydrosim ${_hs} --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_sonar_sllib
              ${_t}/data/sonar/simule_hds_pro.sl2 ${_t}/data/sonar/simule_elite.sl2
              ${OPENBATHY_ROOT}/tests/hydrobridge/data/simule_hum_t19f.DAT
              ${OPENBATHY_ROOT}/tests/hydrobridge/data/simule_rsd_t19f.RSD
              ${OPENBATHY_ROOT}/tests/hydrobridge/data/simule_hds_t19g_xtf_SIMULATED.xtf
              ${OPENBATHY_ROOT}/tests/hydrobridge/data/simule_hds_t19g_jsf_SIMULATED.jsf)
  else()
    message(STATUS "HydroSim (Python avec sllib) introuvable : essai « sonar_sllib » non lancé")
  endif()
  # T19c : flux du protocole Ping refaits par HydroSim (identiques aux copies rangées) et relus par le décodeur
  if(_hs_py AND EXISTS "${_hs}/hydrosim/encoders/ping.py")
    add_test(NAME sonar_ping_hydrosim
      COMMAND ${_hs_py} -I -B ${OPENBATHY_ROOT}/tools/make_t19c_data.py --hydrosim ${_hs} --check
              --exe $<TARGET_FILE:test_sonar_ping> --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_sonar_ping)
  else()
    message(STATUS "HydroSim 0.9.5 (protocole Ping) introuvable : essai « sonar_ping_hydrosim » non lancé")
  endif()

  # lecture croisée avec l'implémentation Python indépendante (tools/hbj.py)
  if(Python3_Interpreter_FOUND)
    # deps/ : copies sans modification, empreintes de deps/README.md (D13)
    add_test(NAME deps COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/check_deps.py)
    add_test(NAME cross_python
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/cross_check.py
              --exe $<TARGET_FILE:test_model> --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_cross)
  elseif(OPENBATHY_REQUIRE_PYTHON)
    message(FATAL_ERROR "Python >= 3.10 introuvable : les essais « cross_python », « deps » et « exports » sont obligatoires")
  else()
    message(WARNING "Python >= 3.10 introuvable : essais « cross_python », « deps » et « exports » non lancés")
  endif()
  set_tests_properties(util model PROPERTIES TIMEOUT 300)
  set_tests_properties(sonar PROPERTIES TIMEOUT 900)  # émulation qemu (armhf) : mosaïques et recalage lents
endif()
