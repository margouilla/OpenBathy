# OpenBathy - HydroBridge : acquisition et traitement des instruments (application autonome, 64 bits)
# Copyright (C) 2026 Marcaurelio Franzetti - GPL-2.0-or-later
#
# Pour l'instant : bibliothèques hb_decode, hb_io (brut MCAP, connexions directes), hb_process (recette « direct »),
# hb_service (sondes, WebSocket du contrat C2) et leurs essais. Construit depuis le
# CMakeLists.txt de la racine (OPENBATHY_ROOT), avec bathycore::util de libs/.

if(MSVC)
  add_compile_definitions(_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR NOMINMAX _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)
  add_compile_options(/utf-8 /W3)
elseif(UNIX)
  add_compile_definitions(_FILE_OFFSET_BITS=64)
  add_compile_options(-Wall -Wextra -Wno-psabi)
endif()

option(HB_BUILD_TESTS "Essais de HydroBridge" ON)

# ---- code tiers figé : MCAP C++ 2.2.0 (MIT, en-têtes seuls), voir deps/README.md
set(HB_MCAP_INCLUDE ${OPENBATHY_ROOT}/deps/mcap-cpp-2.2.0/cpp/mcap/include)

find_package(Threads REQUIRED)

# ---- hb_decode : décodeurs par encodage (NMEA 0183, NMEA 2000, Signal K)
add_library(hb_decode STATIC
  src/decode/Nmea0183.h
  src/decode/Nmea0183.cpp
  src/decode/Nmea2000.h
  src/decode/Nmea2000.cpp
  src/decode/SignalK.h
  src/decode/SignalK.cpp)
target_include_directories(hb_decode PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(hb_decode PRIVATE bathycore::util)
set_target_properties(hb_decode PROPERTIES POSITION_INDEPENDENT_CODE ON
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

# ---- hb_io : adaptateurs MCAP sur la couche de fichiers de bathycore::util, enregistreur et lecteur du brut (C1),
#      connexions directes (T04 : série, UDP, TCP ; un fil par connexion), renvoi vers OpenCPN (T04b)
add_library(hb_io STATIC
  src/io/McapFile.h
  src/io/McapFile.cpp
  src/io/RawRecorder.h
  src/io/RawRecorder.cpp
  src/io/RawReader.h
  src/io/RawReader.cpp
  src/io/NmeaFramer.h
  src/io/NmeaFramer.cpp
  src/io/N2kFramer.h
  src/io/N2kFramer.cpp
  src/io/Transport.h
  src/io/Transport.cpp
  src/io/SignalKTransport.cpp
  src/io/SocketCanTransport.cpp
  src/io/Connection.h
  src/io/Connection.cpp
  src/io/NavForwarder.h
  src/io/NavForwarder.cpp
  src/io/Acquisition.h
  src/io/Acquisition.cpp
  src/io/Message.h
  src/io/Message.cpp)
target_include_directories(hb_io PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_include_directories(hb_io SYSTEM PUBLIC ${HB_MCAP_INCLUDE})
target_link_libraries(hb_io PUBLIC bathycore::util bathycore::net bathycore::sonar hb_decode Threads::Threads)
if(WIN32)
  target_link_libraries(hb_io PUBLIC ws2_32 iphlpapi)
endif()
# Règles MCAP (docs/hydrobridge/HydroBridge_pi-essai-mcap.md) : PUBLIC pour que tout fichier qui inclut MCAP les
# voie à l'identique.
#  - MCAP_PUBLIC vide : aucun symbole MCAP exporté ;
#  - ni lz4 ni zstd (compression None dans les options d'écriture).
target_compile_definitions(hb_io PUBLIC
  MCAP_PUBLIC=
  MCAP_COMPRESSION_NO_LZ4
  MCAP_COMPRESSION_NO_ZSTD)
set_target_properties(hb_io PROPERTIES POSITION_INDEPENDENT_CODE ON
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

# ---- hb_process : traitements ; recette « direct » (sondes à partir des phrases NMEA 0183, contrat C2 § 2 bis)
add_library(hb_process STATIC
  src/process/Clock.h
  src/process/Clock.cpp
  src/process/DirectRecipe.h
  src/process/DirectRecipe.cpp
  src/process/PathOffset.h
  src/process/PathOffset.cpp)
target_include_directories(hb_process PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(hb_process PUBLIC bathycore::model bathycore::sonar hb_decode)
set_target_properties(hb_process PROPERTIES POSITION_INDEPENDENT_CODE ON
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

# ---- hb_service : service du direct (acquisition → recette → lots de sondes, journal .hbj → WebSocket C2)
add_library(hb_service STATIC
  src/service/SoundingStore.h
  src/service/SoundingStore.cpp
  src/service/Service.h
  src/service/Service.cpp
  src/service/Imagery.h
  src/service/Imagery.cpp
  src/service/SonarRecipe.h
  src/service/SonarRecipe.cpp
  src/service/Echogram.h
  src/service/Echogram.cpp
  src/service/Contacts.h
  src/service/Contacts.cpp
  src/service/Suggestions.cpp
  src/service/Seabed.h
  src/service/Seabed.cpp
  src/service/SonarLive.h
  src/service/SonarLive.cpp
  src/service/Journal.h
  src/service/Journal.cpp
  src/service/OpenSonar.h
  src/service/OpenSonar.cpp)
target_include_directories(hb_service PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(hb_service PUBLIC hb_io hb_process bathycore::c2 bathycore::geo bathycore::sonar)
set_target_properties(hb_service PROPERTIES POSITION_INDEPENDENT_CODE ON
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

# ---- page web (T05b) : fichiers de web/ compilés dans l'exécutable (src/app/WebFiles.h)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedWeb.cmake)
set(HB_WEB_FILES
  ${CMAKE_CURRENT_SOURCE_DIR}/web/index.html
  ${CMAKE_CURRENT_SOURCE_DIR}/web/style.css
  ${CMAKE_CURRENT_SOURCE_DIR}/web/echoview.js
  ${CMAKE_CURRENT_SOURCE_DIR}/web/app.js)
hb_embed_web(${CMAKE_CURRENT_BINARY_DIR}/WebFiles.cpp ${HB_WEB_FILES})

# ---- hb_app : service autonome (T05a) — configuration, identifiant d'installation, appairage, commandes, langue
add_library(hb_app STATIC
  src/app/Lang.h
  src/app/Lang.cpp
  src/app/LangEn.inc
  src/app/LangRu.inc
  src/app/Platform.h
  src/app/Platform.cpp
  src/app/Config.h
  src/app/Config.cpp
  src/app/Csb.h
  src/app/Csb.cpp
  src/app/Exports.h
  src/app/Exports.cpp
  src/app/Pairing.h
  src/app/Pairing.cpp
  src/app/App.h
  src/app/App.cpp
  src/app/WebFiles.h
  ${CMAKE_CURRENT_BINARY_DIR}/WebFiles.cpp)
target_include_directories(hb_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(hb_app PUBLIC hb_service)
if(WIN32)
  target_link_libraries(hb_app PUBLIC shell32 ole32)  # SHGetKnownFolderPath, CoTaskMemFree
endif()
set_target_properties(hb_app PROPERTIES POSITION_INDEPENDENT_CODE ON
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

# ---- hb_cli : ligne de commande (T06, A-VALIDER Q28) — info, rejeu (hors ligne et servi), export CSV ; sonar
#      (T14c, A-VALIDER Q46 a) : recalage des journaux d'écran sur la navigation (bathycore::sonar)
add_library(hb_cli STATIC
  src/cli/RawSession.h
  src/cli/RawSession.cpp
  src/cli/Cli.h
  src/cli/Cli.cpp
  src/cli/Sonar.h
  src/cli/Sonar.cpp)
target_include_directories(hb_cli PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(hb_cli PUBLIC hb_app bathycore::sonar)
set_target_properties(hb_cli PROPERTIES POSITION_INDEPENDENT_CODE ON
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

# ---- hydrobridge : exécutable du service et de la ligne de commande (A-VALIDER Q21, Q28)
add_executable(hydrobridge src/app/main.cpp)
target_link_libraries(hydrobridge PRIVATE hb_cli)
target_compile_definitions(hydrobridge PRIVATE HB_VERSION="${PROJECT_VERSION}")
set_target_properties(hydrobridge PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
if(APPLE)
  # signature ad hoc de tout l'exécutable universel (T15) : l'éditeur de liens ne signe que la partie arm64,
  # « codesign --verify » refuse alors le fichier (essai hydrobridge_macos)
  add_custom_command(TARGET hydrobridge POST_BUILD
    COMMAND codesign --force -s - $<TARGET_FILE:hydrobridge> VERBATIM)
endif()

# ---- archive pour un essai à la main, sans publication (T15) :
# cmake --build build --target hb-package  ->  dist/HydroBridge-<version>_<système>-<architecture>.tar.gz (.zip sous
# Windows) : exécutable (page web et traductions incluses), licence GPL, licences du code tiers, adresse des sources
set(HB_PRE "${PD_PRE}" CACHE STRING "suffixe de pré-version de l'archive (ex. dev.12) ; par défaut celui de BathyView")
set(_hb_ver "${PROJECT_VERSION}")
if(HB_PRE)
  set(_hb_ver "${PROJECT_VERSION}-${HB_PRE}")
endif()
if(APPLE)
  set(_hb_sys macos)
  if(CMAKE_OSX_ARCHITECTURES MATCHES ";")
    set(_hb_arch universal)
  elseif(CMAKE_OSX_ARCHITECTURES)
    set(_hb_arch ${CMAKE_OSX_ARCHITECTURES})
  else()
    set(_hb_arch ${CMAKE_HOST_SYSTEM_PROCESSOR})
  endif()
elseif(WIN32)
  set(_hb_sys windows)
  set(_hb_arch x64)
else()
  set(_hb_sys linux)
  set(_hb_arch ${CMAKE_SYSTEM_PROCESSOR})
endif()
add_custom_target(hb-package
  COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:hydrobridge> -DROOT=${OPENBATHY_ROOT}
          -DNAME=HydroBridge-${_hb_ver}_${_hb_sys}-${_hb_arch} -DBIN=${CMAKE_CURRENT_BINARY_DIR}
          -DOUT=${OPENBATHY_ROOT}/dist -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/HbPackage.cmake
  DEPENDS hydrobridge VERBATIM)

# ---- essais
if(HB_BUILD_TESTS)
  add_executable(test_io ${OPENBATHY_ROOT}/tests/hydrobridge/test_io.cpp)
  target_link_libraries(test_io PRIVATE hb_io)
  # fichiers temporaires dans le dossier de compilation, effacés à la fin (gardés en cas d'échec) ;
  # le cas « fichier > 4 Gio » (--gros) n'est pas lancé par ctest : build.ps1 -Gros
  add_test(NAME hydrobridge_io COMMAND test_io --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_io)
  set_tests_properties(hydrobridge_io PROPERTIES TIMEOUT 900)

  # brut MCAP (T03) : session de 2 min en temps réel (20 s avec HB_TEST_LIGHT=1) ; outil `mcap` (doctor, info)
  # lancé s'il est trouvé ici ou donné par la variable HB_MCAP_TOOL, sinon essai sauté et signalé
  add_executable(test_raw ${OPENBATHY_ROOT}/tests/hydrobridge/test_raw.cpp)
  target_link_libraries(test_raw PRIVATE hb_io)
  find_program(HB_MCAP_TOOL NAMES mcap mcap-cli DOC "outil mcap (github.com/foxglove/mcap), facultatif")
  set(_hb_raw_args --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_raw)
  if(HB_MCAP_TOOL)
    list(APPEND _hb_raw_args --mcap ${HB_MCAP_TOOL})
  endif()
  add_test(NAME hydrobridge_raw COMMAND test_raw ${_hb_raw_args})
  set_tests_properties(hydrobridge_raw PROPERTIES TIMEOUT 900)

  # connexions NMEA 0183 directes (T04) : capture HydroSim (données simulées) rejouée en UDP, TCP et série (pty sous
  # Linux / macOS ; sous Windows, paire com0com donnée par HB_TEST_COM=COMa,COMb, sinon sautée et signalée)
  add_executable(test_nmea ${OPENBATHY_ROOT}/tests/hydrobridge/test_nmea.cpp)
  target_link_libraries(test_nmea PRIVATE hb_io)
  set(_hb_nmea_args --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_nmea
    --capture ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_nmea0183.tsv)
  if(HB_MCAP_TOOL)
    list(APPEND _hb_nmea_args --mcap ${HB_MCAP_TOOL})
  endif()
  add_test(NAME hydrobridge_nmea COMMAND test_nmea ${_hb_nmea_args})
  set_tests_properties(hydrobridge_nmea PROPERTIES TIMEOUT 600)

  # NMEA 2000 par passerelle (T09) : lecture (CAN, YD RAW, Actisense ASCII, NGT-1, PGN), valeurs de la capture HydroSim
  # (données simulées) comparées au calcul indépendant (tools/n2k_expected.py), trois passerelles identiques, défauts,
  # découpage, connexions UDP / TCP → brut relu, repères d'horloge, appareils vus
  # T19c : connexion sonar au protocole Ping (copies HydroSim SIMULÉES envoyées en UDP et en TCP, flux abîmé) : état,
  # brut relu octet pour octet, info et rejeu
  add_executable(test_ping ${OPENBATHY_ROOT}/tests/hydrobridge/test_ping.cpp)
  target_link_libraries(test_ping PRIVATE hb_cli)
  add_test(NAME hydrobridge_ping COMMAND test_ping --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_ping
    --data ${OPENBATHY_ROOT}/tests/libs/data/sonar)
  set_tests_properties(hydrobridge_ping PROPERTIES TIMEOUT 300)
  add_executable(test_n2k ${OPENBATHY_ROOT}/tests/hydrobridge/test_n2k.cpp)
  target_link_libraries(test_n2k PRIVATE hb_io)
  add_test(NAME hydrobridge_n2k COMMAND test_n2k --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_n2k
    --capture ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_n2k_t09.tsv
    --decode ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_n2k_decode_t09.tsv)
  set_tests_properties(hydrobridge_n2k PROPERTIES TIMEOUT 300)

  # renvoi de la navigation vers OpenCPN (T04b) : réglages et boucles, renvoi seul (filtres, file pleine), capture
  # HydroSim (données simulées) rejouée en UDP → acquisition → socket d'essai (octet pour octet, dans l'ordre),
  # boucle volontaire refusée, destination absente sans effet sur le brut
  add_executable(test_forward ${OPENBATHY_ROOT}/tests/hydrobridge/test_forward.cpp)
  target_link_libraries(test_forward PRIVATE hb_io)
  add_test(NAME hydrobridge_forward COMMAND test_forward --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_forward
    --capture ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_nmea0183.tsv)
  set_tests_properties(hydrobridge_forward PROPERTIES TIMEOUT 300)

  # service du direct (session 4) : décodage DPT / DBT / RMC / GGA, recette « direct » (chemin par sondeur, position,
  # qualité GNSS), puis capture HydroSim (données simulées) rejouée en UDP → service → clients C2 (direct, resume,
  # fetch par seq et par temps, relecture du .hbj, refus) ; sondes comparées à tests/hydrobridge/data/
  # hydrosim_c2_attendu.tsv (calcul indépendant : tools/c2_expected.py)
  add_executable(test_ws ${OPENBATHY_ROOT}/tests/hydrobridge/test_ws.cpp)
  target_link_libraries(test_ws PRIVATE hb_service)
  if(WIN32)
    target_link_libraries(test_ws PRIVATE winmm)  # timeBeginPeriod : rejeu cadencé à la ms
  endif()
  set(_hb_cross ${CMAKE_CURRENT_BINARY_DIR}/ws_croise)
  add_test(NAME hydrobridge_ws COMMAND test_ws --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_ws
    --capture ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_nmea0183.tsv
    --expected ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_c2_attendu.tsv --cross ${_hb_cross})
  set_tests_properties(hydrobridge_ws PROPERTIES TIMEOUT 600 FIXTURES_SETUP hb_ws_croise)
  # corrections navire (T08) : captures HydroSim (données simulées) passées dans la recette « direct » 0.2 au temps
  # simulé, réglages lus dans l'entête du fichier attendu ; sondes comparées au calcul indépendant
  # (tools/c2_expected.py --cas) : Ellipse-D (HDT, $PASHR sbg) et HS75 avec THS et XDR
  add_executable(test_recipe_capture ${OPENBATHY_ROOT}/tests/hydrobridge/test_recipe_capture.cpp)
  target_link_libraries(test_recipe_capture PRIVATE hb_app)
  add_test(NAME hydrobridge_recette_t08 COMMAND test_recipe_capture
    --capture ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_nmea0183_t08.tsv
    --expected ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_c2_attendu_t08.tsv --nav HDT,PASHR,PASHR --horloge pc)
  add_test(NAME hydrobridge_recette_t08_xdr COMMAND test_recipe_capture
    --capture ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_nmea0183_t08_xdr.tsv
    --expected ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_c2_attendu_t08_xdr.tsv --nav THS,XDR,- --horloge pc)
  # NMEA 2000 par passerelle (T09) : capture HydroSim (données simulées) d'une dorsale lue par chacune des trois
  # passerelles (YD RAW, Actisense ASCII, NGT-1) ; recette 0.3, mêmes sondes attendues par les trois chemins
  # (calcul indépendant : tools/n2k_expected.py)
  foreach(_gw yd ascii ngt1)
    add_test(NAME hydrobridge_recette_t09_${_gw} COMMAND test_recipe_capture
      --capture ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_n2k_t09.tsv
      --expected ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_c2_attendu_t09.tsv
      --nav "PGN 127250,PGN 127257,PGN 127252" --gateway ${_gw} --horloge pc)
  endforeach()
  # horloge et latences (T10) : capture HydroSim (données simulées) avec gigue de latence, horloge du GNSS décalée,
  # dérivant et sautant de -2 s, GNSS coupé 6 s ; horloge du PC de l'essai à +2,1 s et 30 ppm ; recette 0.4 (modèle
  # d'horloge, latences réglées) par les trois passerelles, sondes comparées au calcul indépendant
  # (tools/t10_expected.py) ; horloge et compteurs écrits pour hydrobridge_t10_compteurs
  set(_hb_t10 ${CMAKE_CURRENT_BINARY_DIR}/t10)
  file(MAKE_DIRECTORY ${_hb_t10})
  foreach(_gw yd ascii ngt1)
    add_test(NAME hydrobridge_recette_t10_${_gw} COMMAND test_recipe_capture
      --capture ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_n2k_t10.tsv
      --expected ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_c2_attendu_t10.tsv
      --nav "PGN 127250,PGN 127257,PGN 127252" --gateway ${_gw} --horloge gnss --pc-decalage 2.1 --pc-derive 30
      --compteurs ${_hb_t10}/compteurs_${_gw}.txt)
    set_tests_properties(hydrobridge_recette_t10_${_gw} PROPERTIES FIXTURES_SETUP hb_t10_${_gw})
  endforeach()
  # recette 0.5 (T10b, A-VALIDER Q38) : capture T10b (assiette 127257 à 1 Hz avec gigue, DST810 à 0,05 s en NMEA 2000
  # et 0,2 s en NMEA 0183) : sondes comparées au calcul indépendant ; écart entre chemins écrit pour
  # hydrobridge_t10b_compteurs
  foreach(_gw yd ascii ngt1)
    add_test(NAME hydrobridge_recette_t10b_${_gw} COMMAND test_recipe_capture
      --capture ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_n2k_t10b.tsv
      --expected ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_c2_attendu_t10b.tsv
      --nav "PGN 127250,PGN 127257,PGN 127252" --gateway ${_gw} --horloge gnss --pc-decalage 2.1 --pc-derive 30
      --compteurs ${_hb_t10}/compteurs_t10b_${_gw}.txt)
    set_tests_properties(hydrobridge_recette_t10b_${_gw} PROPERTIES FIXTURES_SETUP hb_t10b_${_gw})
  endforeach()
  # recette 0.6 (T11, A-VALIDER Q39) : capture T11 (second récepteur NMEA 0183, RTK flottant, coupures, estimes,
  # perte du fix, position figée, saut de 50 m) : sondes et drapeau estime comparés au calcul indépendant
  # (tools/t11_expected.py) ; compteurs GNSS et changements de récepteur écrits pour hydrobridge_t11_compteurs
  foreach(_gw yd ascii ngt1)
    add_test(NAME hydrobridge_recette_t11_${_gw} COMMAND test_recipe_capture
      --capture ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_n2k_t11.tsv
      --expected ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_c2_attendu_t11.tsv
      --nav "PGN 127250,PGN 127257,PGN 127252" --gateway ${_gw} --horloge gnss --pc-decalage 2.1 --pc-derive 30
      --compteurs ${_hb_t10}/compteurs_t11_${_gw}.txt)
    set_tests_properties(hydrobridge_recette_t11_${_gw} PROPERTIES FIXTURES_SETUP hb_t11_${_gw})
  endforeach()
  # recette 0.10 (T12, A-VALIDER Q42) : capture d'un vrai serveur Signal K alimenté par HydroSim (défauts de T11) :
  # messages reçus du serveur lus par une connexion Signal K, sondes comparées au calcul indépendant
  # (tools/t12_expected.py) ; compteurs écrits pour hydrobridge_t12_compteurs
  add_test(NAME hydrobridge_recette_t12 COMMAND test_recipe_capture
    --capture ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_signalk_t12.tsv
    --expected ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_c2_attendu_t12.tsv
    --nav "Signal K (PGN 127250),Signal K (PGN 127257),-" --horloge gnss --pc-decalage 2.1 --pc-derive 30
    --compteurs ${_hb_t10}/compteurs_t12.txt)
  set_tests_properties(hydrobridge_recette_t12 PROPERTIES FIXTURES_SETUP hb_t12)
  # Signal K et sources ignorées (T12, A-VALIDER Q42) : messages, dates, réglages, recette sur des messages
  # fabriqués, connexion à un serveur WebSocket local qui joue un serveur Signal K (brut, repères, reconnexion, refus)
  add_executable(test_signalk ${OPENBATHY_ROOT}/tests/hydrobridge/test_signalk.cpp)
  target_link_libraries(test_signalk PRIVATE hb_app)
  add_test(NAME hydrobridge_signalk COMMAND test_signalk --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_signalk)
  # SocketCAN (T13, A-VALIDER Q43) : n2k-socketcan = YD RAW sur la capture T09, réglages, refus hors Linux ;
  # bus virtuel si HB_VCAN est donné (CI Linux : vcan0)
  add_executable(test_socketcan ${OPENBATHY_ROOT}/tests/hydrobridge/test_socketcan.cpp)
  target_link_libraries(test_socketcan PRIVATE hb_app)
  add_test(NAME hydrobridge_socketcan COMMAND test_socketcan
    --capture ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_n2k_t09.tsv)
  # modèle d'horloge et latences (T10) : enveloppe basse, sauts, source, recette 0.4 sur des phrases fabriquées
  # (heure GNSS, rejeu = direct, heure du PC, $PASHR, saut), réglages latency_s
  add_executable(test_clock ${OPENBATHY_ROOT}/tests/hydrobridge/test_clock.cpp)
  target_link_libraries(test_clock PRIVATE hb_app)
  add_test(NAME hydrobridge_clock COMMAND test_clock)
  # qualité GNSS et estime (T11, recette 0.6) : estime de HydroBridge, choix du récepteur, saut et nouvelle trace,
  # position figée, géométrie faible, estime par cap et vitesse surface, réglages « gnss »
  add_executable(test_gnss ${OPENBATHY_ROOT}/tests/hydrobridge/test_gnss.cpp)
  target_link_libraries(test_gnss PRIVATE hb_app)
  add_test(NAME hydrobridge_gnss COMMAND test_gnss)
  # service autonome (T05a) : configuration, identifiant d'installation, appairage, commandes, début / fin
  # d'enregistrement, pages HTTP, capture HydroSim (données simulées) rejouée ; puis l'exécutable lui-même (lancé,
  # page et WebSocket, arrêt propre) ; NMEA 2000 dans l'état (T09b : capture T09, sortie YD RAW)
  add_executable(test_app ${OPENBATHY_ROOT}/tests/hydrobridge/test_app.cpp)
  target_link_libraries(test_app PRIVATE hb_app)
  add_test(NAME hydrobridge_app COMMAND test_app --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_app
    --capture ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_nmea0183.tsv --web ${CMAKE_CURRENT_SOURCE_DIR}/web
    --n2k ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_n2k_t09.tsv --exe $<TARGET_FILE:hydrobridge>)
  set_tests_properties(hydrobridge_app PROPERTIES TIMEOUT 300)

  # ligne de commande (T06) : export d'un journal fabriqué (CSV attendu, relu aussi par l'essai de BathyView) ; session
  # enregistrée par le service (capture HydroSim, données simulées, ×10) puis rejeu hors ligne (= direct), info, brut
  # coupé / abîmé, export, rejeu servi (×20) ; CSV et journal copiés pour tools/check_csv.py
  add_executable(test_cli ${OPENBATHY_ROOT}/tests/hydrobridge/test_cli.cpp)
  target_link_libraries(test_cli PRIVATE hb_cli)
  set(_hb_cli_fixture ${CMAKE_CURRENT_BINARY_DIR}/cli_csv)
  add_test(NAME hydrobridge_cli COMMAND test_cli --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_cli
    --capture ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_nmea0183.tsv
    --expected-csv ${OPENBATHY_ROOT}/tests/hydrobridge/data/export_attendu.csv --fixture ${_hb_cli_fixture}
    --capture-t08 ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_nmea0183_t08.tsv
    --capture-t09 ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_n2k_t09.tsv
    --capture-t10 ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_n2k_t10.tsv
    --capture-t11 ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_n2k_t11.tsv
    --capture-t12 ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_signalk_t12.tsv)
  set_tests_properties(hydrobridge_cli PROPERTIES TIMEOUT 300 FIXTURES_SETUP hb_cli_csv)

  # commande sonar (T14c, A-VALIDER Q46 a, g, h) : brut fabriqué à partir d'une capture HydroSim (données simulées :
  # HS75, DST810 et écran qui envoie sa profondeur en NMEA 2000), journaux de deux écrans de la même exécution, copies
  # à l'heure décalée et dérivante ; recalage par les profondeurs puis par la route retrouvé à moins de 0,05 s, repli,
  # --decalage, recette « sonar », journaux et brut inchangés
  add_executable(test_sonar_cmd ${OPENBATHY_ROOT}/tests/hydrobridge/test_sonar_cmd.cpp)
  target_link_libraries(test_sonar_cmd PRIVATE hb_cli)
  set(_hb_d ${OPENBATHY_ROOT}/tests/hydrobridge/data)
  add_test(NAME hydrobridge_sonar COMMAND test_sonar_cmd --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_sonar
    --capture ${_hb_d}/hydrosim_n2k_t14c.tsv --nav ${_hb_d}/hydrosim_nav_t14c.tsv
    --log-nmea ${_hb_d}/simule_ecran_nmea.sl2 --log-seul ${_hb_d}/simule_ecran_seul.sl2)
  set_tests_properties(hydrobridge_sonar PROPERTIES TIMEOUT 300)
  # mosaïque du sonar latéral avec la navigation de HydroBridge (T14d) : set aux cibles de HydroSim, réduit ; journaux
  # Humminbird et Garmin (T19f), XTF et JSF (T19g, écrivains HS-2 de HydroSim) du même navire
  add_executable(test_sonar_mosaic ${OPENBATHY_ROOT}/tests/hydrobridge/test_sonar_mosaic.cpp)
  target_link_libraries(test_sonar_mosaic PRIVATE hb_cli)
  add_test(NAME hydrobridge_sonar_mosaic COMMAND test_sonar_mosaic --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_sonar_mosaic
    --capture ${_hb_d}/hydrosim_n2k_t14d.tsv --nav ${_hb_d}/hydrosim_nav_t14d.tsv
    --cibles ${_hb_d}/hydrosim_cibles_t14d.tsv --lateral ${_hb_d}/hydrosim_lateral_t14d.tsv
    --log ${_hb_d}/simule_hds_t14d.sl2
    --journaux ${_hb_d}/hydrosim_journaux_t19f.tsv --log-hum ${_hb_d}/simule_hum_t19f.DAT
    --log-rsd ${_hb_d}/simule_rsd_t19f.RSD
    --journaux-xtf ${_hb_d}/hydrosim_journaux_t19g.tsv --log-xtf ${_hb_d}/simule_hds_t19g_xtf_SIMULATED.xtf
    --log-jsf ${_hb_d}/simule_hds_t19g_jsf_SIMULATED.jsf)
  set_tests_properties(hydrobridge_sonar_mosaic PROPERTIES TIMEOUT 600)
  # mosaïque servie en tuiles à BathyView (T14e) : rejeu servi, client du direct de libs/c2, tuiles comparées au
  # GeoTIFF relu et découpé par libs/geo, fetch d'une emprise, resume.tiles, débit
  add_executable(test_sonar_tiles ${OPENBATHY_ROOT}/tests/hydrobridge/test_sonar_tiles.cpp)
  target_link_libraries(test_sonar_tiles PRIVATE hb_cli)
  add_test(NAME hydrobridge_sonar_tiles COMMAND test_sonar_tiles --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_sonar_tiles
    --capture ${_hb_d}/hydrosim_n2k_t14d.tsv --log ${_hb_d}/simule_hds_t14d.sl2)
  set_tests_properties(hydrobridge_sonar_tiles PROPERTIES TIMEOUT 600)
  # mosaïque en direct sur relecture d'un journal (T19b) : rejeu servi avec --sonar, tuiles = LiveSideScan, remplacée
  # par la mosaïque de post-traitement ; service et source dans l'essai : rattrapage, délai, débit, temps
  add_executable(test_sonar_live_hb ${OPENBATHY_ROOT}/tests/hydrobridge/test_sonar_live.cpp)
  target_link_libraries(test_sonar_live_hb PRIVATE hb_cli)
  add_test(NAME hydrobridge_sonar_live COMMAND test_sonar_live_hb --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_sonar_live
    --capture ${_hb_d}/hydrosim_n2k_t14d.tsv --log ${_hb_d}/simule_hds_t14d.sl2
    --autre ${_hb_d}/simule_hum_t19f.DAT --autre ${_hb_d}/simule_rsd_t19f.RSD)
  set_tests_properties(hydrobridge_sonar_live PROPERTIES TIMEOUT 900)
  # sonars au protocole Ping ouverts en direct (T19d) : données préparées de tests/libs/data/sonar/t19d (brut
  # fabriqué, rejeu servi) ; sondes du Ping 1D comparées à truth_depth, cibles retrouvées sur la mosaïque en direct
  # de l'Omniscan, échogramme en direct de la page
  add_executable(test_open_sonar ${OPENBATHY_ROOT}/tests/hydrobridge/test_open_sonar.cpp)
  target_link_libraries(test_open_sonar PRIVATE hb_cli)
  add_test(NAME hydrobridge_open_sonar COMMAND test_open_sonar --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_open_sonar
    --data ${OPENBATHY_ROOT}/tests/libs/data/sonar/t19d)
  set_tests_properties(hydrobridge_open_sonar PROPERTIES TIMEOUT 900)
  # sondes d'un journal d'écran avec les attributs de fond (T14f) : set de nature du fond de HydroSim, réduit ;
  # attributs comparés à la dureté vraie ; journal et export CSV copiés pour tools/check_csv.py et tools/hbj.py
  add_executable(test_sonar_soundings ${OPENBATHY_ROOT}/tests/hydrobridge/test_sonar_soundings.cpp)
  target_link_libraries(test_sonar_soundings PRIVATE hb_cli)
  set(_hb_sondes_fixture ${CMAKE_CURRENT_BINARY_DIR}/sondes_csv)
  add_test(NAME hydrobridge_sonar_soundings COMMAND test_sonar_soundings
    --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_sonar_soundings --capture ${_hb_d}/hydrosim_n2k_t14f.tsv
    --fond ${_hb_d}/hydrosim_fond_t14f.tsv --log ${_hb_d}/simule_hds_t14f.sl2 --fixture ${_hb_sondes_fixture})
  set_tests_properties(hydrobridge_sonar_soundings PROPERTIES TIMEOUT 600 FIXTURES_SETUP hb_sondes_csv)

  # échogramme en relecture (T14g) : écran du registre et --immersion de la commande sonar ; service : journaux,
  # voies, curseur (navigation de HydroBridge), images PNG, cache, erreurs ; mesures du rendu d'un écran
  add_executable(test_echogram ${OPENBATHY_ROOT}/tests/hydrobridge/test_echogram.cpp)
  target_link_libraries(test_echogram PRIVATE hb_cli)
  add_test(NAME hydrobridge_echogram COMMAND test_echogram --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_echogram
    --capture ${_hb_d}/hydrosim_n2k_t14f.tsv --log ${_hb_d}/simule_hds_t14f.sl2
    --autre ${OPENBATHY_ROOT}/tests/libs/data/sonar/simule_gen_9xx.DAT
    --autre ${OPENBATHY_ROOT}/tests/libs/data/sonar/simule_gen.RSD)
  set_tests_properties(hydrobridge_echogram PROPERTIES TIMEOUT 600)

  # contacts (T19e) : commandes de la page (mesure, ajout, modification, suppression), GPX relu, client de libs/c2,
  # reprise après redémarrage ; épave, roche et bloc comparés à la vérité de HydroSim, sur journal et en direct
  add_executable(test_contacts ${OPENBATHY_ROOT}/tests/hydrobridge/test_contacts.cpp)
  target_link_libraries(test_contacts PRIVATE hb_cli)
  add_test(NAME hydrobridge_contacts COMMAND test_contacts --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_contacts
    --capture ${_hb_d}/hydrosim_n2k_t14f.tsv --t19e ${OPENBATHY_ROOT}/tests/libs/data/sonar/t19e
    --t19d ${OPENBATHY_ROOT}/tests/libs/data/sonar/t19d)
  set_tests_properties(hydrobridge_contacts PROPERTIES TIMEOUT 300)

  # classes de fond (T19i, A-VALIDER Q73) : commandes de la page, calcul contre la vérité de HydroSim, groupes, noms
  # gardés, refus, produit servi à BathyView
  add_executable(test_seabed ${OPENBATHY_ROOT}/tests/hydrobridge/test_seabed.cpp)
  target_link_libraries(test_seabed PRIVATE hb_cli)
  add_test(NAME hydrobridge_seabed COMMAND test_seabed --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_seabed
    --t19i ${OPENBATHY_ROOT}/tests/libs/data/sonar/t19i --autre ${_hb_d}/simule_hds_t19g_xtf_SIMULATED.xtf
    --espace ${_hb_d}/simule_ecran_nmea.sl2 --profond ${_hb_d}/simule_hds_t14f.sl2)
  set_tests_properties(hydrobridge_seabed PROPERTIES TIMEOUT 300)

  # exports pour la recherche (T19h, A-VALIDER Q71) : sessions fabriquées, page (droits, intervalle, CSB par ticket) et
  # ligne de commande ; fichiers relus par tools/check_data_exports.py (hydrobridge_exports_relus)
  add_executable(test_exports ${OPENBATHY_ROOT}/tests/hydrobridge/test_exports.cpp)
  target_link_libraries(test_exports PRIVATE hb_cli)
  set(_hb_exports ${CMAKE_CURRENT_BINARY_DIR}/exports_t19h)
  add_test(NAME hydrobridge_exports COMMAND test_exports --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_exports
    --out ${_hb_exports})
  set_tests_properties(hydrobridge_exports PROPERTIES TIMEOUT 120 FIXTURES_SETUP hb_exports)

  # page web : syntaxe du JavaScript (Node.js, s'il est là ; présent sur les machines de la CI)
  find_program(HB_NODE NAMES node nodejs DOC "Node.js, facultatif (essai hydrobridge_page_js)")
  if(HB_NODE)
    add_test(NAME hydrobridge_page_js COMMAND ${HB_NODE} --check ${CMAKE_CURRENT_SOURCE_DIR}/web/app.js)
    # logique de l'échogramme de la page (T19j) : axe du temps commun, échelle et zoom de la profondeur, gestes,
    # disposition gardée par le navigateur
    add_test(NAME hydrobridge_page_echo COMMAND ${HB_NODE} ${OPENBATHY_ROOT}/tests/hydrobridge/test_echoview.js
      ${CMAKE_CURRENT_SOURCE_DIR}/web/echoview.js)
  endif()

  find_package(Python3 3.10 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    # table de traduction : tout texte Tr("…") de HydroBridge traduit en anglais (A-VALIDER Q25)
    add_test(NAME hydrobridge_lang COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/check_lang.py
      --root ${OPENBATHY_ROOT})
    if(APPLE)
      # exécutable envoyé à un testeur (T15) : architectures, macOS minimum, bibliothèques du système seulement,
      # signature ad hoc valide (Apple Silicon), lancement
      add_test(NAME hydrobridge_macos COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/check_macos_binary.py
        $<TARGET_FILE:hydrobridge> --archs ${OB_MACOS_ARCHS} ${OB_MACOS_MIN_ARGS} --run=--version)
    endif()
    add_test(NAME hydrobridge_c2_attendu
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/c2_expected.py --check)
    # recette 0.2 (T08) : fichiers attendus reproduits ; corrections comparées à la vérité de HydroSim (seuils et
    # raisons : THRESHOLDS de tools/c2_expected.py)
    foreach(_cas t08 t08_xdr)
      add_test(NAME hydrobridge_c2_attendu_${_cas}
        COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/c2_expected.py --cas ${_cas} --check)
    endforeach()
    # NMEA 2000 (T09) : messages des trois passerelles identiques, sondes et valeurs décodées attendues reproduites ;
    # flux PGN 128267 comparé à la vérité de HydroSim (seuils de T08)
    add_test(NAME hydrobridge_n2k_attendu
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/n2k_expected.py --check)
    add_test(NAME hydrobridge_verite_t09
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/n2k_expected.py
              --verite ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_verite_t09.tsv)
    # horloge et latences (T10) : sondes attendues reproduites ; horloge et compteurs de l'essai C++ (trois
    # passerelles) identiques au calcul indépendant ; comparaison à la vérité avant (0.3) / après (0.4)
    add_test(NAME hydrobridge_t10_attendu
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/t10_expected.py --check)
    foreach(_gw yd ascii ngt1)
      add_test(NAME hydrobridge_t10_compteurs_${_gw}
        COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/t10_expected.py
                --compteurs ${_hb_t10}/compteurs_${_gw}.txt)
      set_tests_properties(hydrobridge_t10_compteurs_${_gw} PROPERTIES FIXTURES_REQUIRED hb_t10_${_gw})
    endforeach()
    add_test(NAME hydrobridge_verite_t10
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/t10_expected.py
              --verite ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_verite_t10.tsv)
    # recette 0.5 (T10b) : sondes attendues reproduites ; horloge, compteurs et écart entre chemins de l'essai C++
    # identiques au calcul indépendant ; vérité : travers corrigé avec l'assiette à 1 Hz, écart entre chemins mesuré
    add_test(NAME hydrobridge_t10b_attendu
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/t10_expected.py --cas t10b --check)
    foreach(_gw yd ascii ngt1)
      add_test(NAME hydrobridge_t10b_compteurs_${_gw}
        COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/t10_expected.py --cas t10b
                --compteurs ${_hb_t10}/compteurs_t10b_${_gw}.txt)
      set_tests_properties(hydrobridge_t10b_compteurs_${_gw} PROPERTIES FIXTURES_REQUIRED hb_t10b_${_gw})
    endforeach()
    add_test(NAME hydrobridge_verite_t10b
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/t10_expected.py --cas t10b
              --verite ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_verite_t10b.tsv)
    # recette 0.6 (T11) : sondes attendues reproduites ; compteurs GNSS, changements de récepteur et horloge de
    # l'essai C++ identiques au calcul indépendant ; vérité : erreur horizontale par période (fix, estime du
    # récepteur, estime de HydroBridge), estime exactement sur les périodes sans fix, saut et position figée écartés
    add_test(NAME hydrobridge_t11_attendu
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/t11_expected.py --check)
    foreach(_gw yd ascii ngt1)
      add_test(NAME hydrobridge_t11_compteurs_${_gw}
        COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/t11_expected.py
                --compteurs ${_hb_t10}/compteurs_t11_${_gw}.txt)
      set_tests_properties(hydrobridge_t11_compteurs_${_gw} PROPERTIES FIXTURES_REQUIRED hb_t11_${_gw})
    endforeach()
    add_test(NAME hydrobridge_verite_t11
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/t11_expected.py
              --verite ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_verite_t11.tsv
              --defauts ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_defauts_t11.tsv)
    # recette 0.10 (T12) : sondes attendues reproduites ; horloge et compteurs GNSS de l'essai C++ identiques au calcul
    # indépendant ; vérité : seuils de T11, hors arrêts mesurés du serveur Signal K et début de la lecture
    add_test(NAME hydrobridge_t12_attendu
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/t12_expected.py --check)
    add_test(NAME hydrobridge_t12_compteurs
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/t12_expected.py
              --compteurs ${_hb_t10}/compteurs_t12.txt)
    set_tests_properties(hydrobridge_t12_compteurs PROPERTIES FIXTURES_REQUIRED hb_t12)
    add_test(NAME hydrobridge_verite_t12
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/t12_expected.py
              --verite ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_verite_t12.tsv
              --defauts ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_defauts_t12.tsv)
    add_test(NAME hydrobridge_verite_t08
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/c2_expected.py --cas t08
              --verite ${OPENBATHY_ROOT}/tests/hydrobridge/data/hydrosim_verite_t08.tsv)
    # essai croisé : sondes de hydrobridge_ws recalculées par tools/c2_expected.py aux heures de réception réelles
    # (relues dans le brut), comparées exactement ; indépendant du rythme de la machine
    add_test(NAME hydrobridge_ws_croise
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/c2_expected.py
              --capture ${_hb_cross}/recu.tsv --compare ${_hb_cross}/sondes.tsv)
    set_tests_properties(hydrobridge_ws_croise PROPERTIES FIXTURES_REQUIRED hb_ws_croise)
    # essai croisé de l'export CSV (T06) : CSV relu et comparé au .hbj lu par tools/hbj.py (calcul indépendant) ;
    # CSV attendu de l'essai du journal fabriqué contrôlé de même
    add_test(NAME hydrobridge_cli_csv
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/check_csv.py
              --hbj ${_hb_cli_fixture}/direct.hbj --csv ${_hb_cli_fixture}/direct_SIMULATION.csv)
    set_tests_properties(hydrobridge_cli_csv PROPERTIES FIXTURES_REQUIRED hb_cli_csv)
    add_test(NAME hydrobridge_cli_csv_fixe
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/check_csv.py
              --hbj ${_hb_cli_fixture}/fixe.hbj --csv ${OPENBATHY_ROOT}/tests/hydrobridge/data/export_attendu.csv)
    set_tests_properties(hydrobridge_cli_csv_fixe PROPERTIES FIXTURES_REQUIRED hb_cli_csv)
    # exports (T19h) : colonnes, géométrie, marque SIMULATION, schéma CSB officiel ; fautes volontaires vues
    add_test(NAME hydrobridge_exports_relus
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/check_data_exports.py --selftest
              --expect csv,gpx,geojson,recipes,tif,classes,csb,csbcsv ${_hb_exports})
    set_tests_properties(hydrobridge_exports_relus PROPERTIES FIXTURES_REQUIRED hb_exports)
    # essais croisés des sondes d'un journal d'écran (T14f) : export CSV comparé au .hbj lu par tools/hbj.py ;
    # ordre des sondes dans chaque flux (G5)
    add_test(NAME hydrobridge_sondes_csv
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/check_csv.py
              --hbj ${_hb_sondes_fixture}/sondes.hbj --csv ${_hb_sondes_fixture}/sondes_SIMULATION.csv)
    add_test(NAME hydrobridge_sondes_hbj
      COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/hbj.py check ${_hb_sondes_fixture}/sondes.hbj)
    set_tests_properties(hydrobridge_sondes_csv hydrobridge_sondes_hbj PROPERTIES FIXTURES_REQUIRED hb_sondes_csv)
  endif()
endif()
