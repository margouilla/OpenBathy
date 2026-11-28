# bathycore - code partagé de la chaîne libre de bathymétrie OpenCPN
# Copyright (C) 2026 Marcaurelio Franzetti - GPL-2.0-or-later
#
# Une cible statique par partie (architecture § 8.1) : bathycore::util, bathycore::model ; code tiers dans deps/
# (D13), en cibles à part.
# Utilisable seul (essais) ou depuis un module par add_subdirectory(extern/bathycore).
cmake_minimum_required(VERSION 3.16)
project(bathycore VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Essais seulement quand bathycore est le projet principal (pas depuis un module)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(_bc_top ON)
else()
  set(_bc_top OFF)
endif()
option(BATHYCORE_BUILD_TESTS "Essais de bathycore" ${_bc_top})
option(BATHYCORE_REQUIRE_PYTHON "Erreur si Python >= 3.10 manque (lecture croisée obligatoire, CI)" OFF)
if(_bc_top AND NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Type de compilation" FORCE)
endif()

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
add_library(bathycore_deps_miniz STATIC deps/miniz-3.1.2/miniz.c)
target_include_directories(bathycore_deps_miniz SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/deps/miniz-3.1.2)
target_compile_definitions(bathycore_deps_miniz PUBLIC
  MINIZ_NO_STDIO MINIZ_NO_TIME MINIZ_NO_ARCHIVE_APIS MINIZ_NO_ZLIB_COMPATIBLE_NAMES)

add_library(bathycore_deps_lzma STATIC
  deps/lzma-26.06/7zAlloc.c deps/lzma-26.06/7zArcIn.c deps/lzma-26.06/7zBuf.c deps/lzma-26.06/7zCrc.c
  deps/lzma-26.06/7zCrcOpt.c deps/lzma-26.06/7zDec.c deps/lzma-26.06/7zStream.c deps/lzma-26.06/Bcj2.c
  deps/lzma-26.06/Bra.c deps/lzma-26.06/Bra86.c deps/lzma-26.06/BraIA64.c deps/lzma-26.06/CpuArch.c
  deps/lzma-26.06/Delta.c deps/lzma-26.06/Lzma2Dec.c deps/lzma-26.06/LzmaDec.c)
target_include_directories(bathycore_deps_lzma SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/deps/lzma-26.06)

foreach(_d bathycore_deps_miniz bathycore_deps_lzma)
  set_target_properties(${_d} PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
  if(MSVC)
    target_compile_options(${_d} PRIVATE /W0)
  else()
    target_compile_options(${_d} PRIVATE -w)
  endif()
endforeach()

# ---- util : ouverture de fichiers (chemins UTF-8, positions 64 bits), nombres, JSON, SHA-256, décompression
# (zlib, archives zip / 7z) ; ne dépend que de deps/
add_library(bathycore_util STATIC
  util/include/bathycore/util/Archive.h
  util/include/bathycore/util/FileOpen.h
  util/include/bathycore/util/Json.h
  util/include/bathycore/util/Number.h
  util/include/bathycore/util/Sha256.h
  util/include/bathycore/util/Text.h
  util/include/bathycore/util/Zlib.h
  util/src/Archive.cpp
  util/src/FileOpen.cpp
  util/src/Json.cpp
  util/src/Number.cpp
  util/src/Sha256.cpp
  util/src/Text.cpp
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

# ---- essais
if(BATHYCORE_BUILD_TESTS)
  enable_testing()
  find_package(Python3 3.10 COMPONENTS Interpreter)
  add_executable(test_util tests/test_util.cpp)
  target_link_libraries(test_util PRIVATE bathycore::util)
  target_compile_definitions(test_util PRIVATE BATHYCORE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
  # --gros (fichier > 4 Gio) : lancé à part (build.ps1 -Gros, CI des plateformes 32 bits)
  add_test(NAME util COMMAND test_util --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_util)

  # cohabitation avec un autre plugin qui exporte miniz / zlib / LZMA (D13) : aucun symbole de deps/ visible
  add_library(test_plugin_a MODULE tests/plugin/plugin_a.cpp)
  target_link_libraries(test_plugin_a PRIVATE bathycore::util bathycore::model)
  add_library(test_plugin_b MODULE tests/plugin/plugin_b.c)
  add_executable(test_plugin_host tests/plugin/host.cpp)
  target_link_libraries(test_plugin_host PRIVATE ${CMAKE_DL_LIBS})
  set(_bc_plugin_args $<TARGET_FILE:test_plugin_a> $<TARGET_FILE:test_plugin_b>
      ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/archives/simule_deflate.zip
      ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/archives/simule_lzma2.7z)
  find_package(ZLIB QUIET)
  if(ZLIB_FOUND)
    add_library(test_plugin_c MODULE tests/plugin/plugin_c.c)
    target_link_libraries(test_plugin_c PRIVATE ZLIB::ZLIB)
    list(APPEND _bc_plugin_args $<TARGET_FILE:test_plugin_c>)
  endif()
  add_test(NAME plugins COMMAND test_plugin_host ${_bc_plugin_args})
  # export de symboles : le plugin A (util + model + deps/) n'exporte que bc_plugin_a_check
  if(Python3_Interpreter_FOUND)
    add_test(NAME exports COMMAND ${Python3_EXECUTABLE} -I -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_exports.py
             $<TARGET_FILE:test_plugin_a> --allow bc_plugin_a_check)
  endif()

  add_executable(test_model tests/test_model.cpp)
  target_link_libraries(test_model PRIVATE bathycore::model)
  target_compile_definitions(test_model PRIVATE BATHYCORE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
  add_test(NAME model COMMAND test_model --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_model)

  # lecture croisée avec l'implémentation Python indépendante (tools/hbj.py)
  if(Python3_Interpreter_FOUND)
    # deps/ : copies sans modification, empreintes de deps/README.md (D13)
    add_test(NAME deps COMMAND ${Python3_EXECUTABLE} -I -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_deps.py)
    add_test(NAME cross_python
      COMMAND ${Python3_EXECUTABLE} -I -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/cross_check.py
              --exe $<TARGET_FILE:test_model> --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_cross)
  elseif(BATHYCORE_REQUIRE_PYTHON)
    message(FATAL_ERROR "Python >= 3.10 introuvable : les essais « cross_python », « deps » et « exports » sont obligatoires")
  else()
    message(WARNING "Python >= 3.10 introuvable : essais « cross_python », « deps » et « exports » non lancés")
  endif()
  set_tests_properties(util model PROPERTIES TIMEOUT 300)
endif()
