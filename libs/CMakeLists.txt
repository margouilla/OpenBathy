# bathycore - code partagé de la chaîne libre de bathymétrie OpenCPN
# Copyright (C) 2026 Marcaurelio Franzetti - GPL-2.0-or-later
#
# Une cible statique par partie (architecture § 8.1) : bathycore::util, bathycore::model.
# Utilisable seul (essais) ou depuis un module par add_subdirectory(extern/bathycore).
cmake_minimum_required(VERSION 3.16)
project(bathycore VERSION 0.1.1 LANGUAGES CXX)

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

# ---- util : ouverture de fichiers (chemins UTF-8, positions 64 bits), nombres, JSON, SHA-256 ; ne dépend de rien
add_library(bathycore_util STATIC
  util/include/bathycore/util/FileOpen.h
  util/include/bathycore/util/Json.h
  util/include/bathycore/util/Number.h
  util/include/bathycore/util/Sha256.h
  util/src/FileOpen.cpp
  util/src/Json.cpp
  util/src/Number.cpp
  util/src/Sha256.cpp)
target_include_directories(bathycore_util PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/util/include)
set_target_properties(bathycore_util PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_library(bathycore::util ALIAS bathycore_util)

# ---- model : journal de session .hbj (contrat C2) ; dépend de util
add_library(bathycore_model STATIC
  model/include/bathycore/model/Hbj.h
  model/src/Hbj.cpp)
target_include_directories(bathycore_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/model/include)
target_link_libraries(bathycore_model PUBLIC bathycore::util)
set_target_properties(bathycore_model PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_library(bathycore::model ALIAS bathycore_model)

# ---- essais
if(BATHYCORE_BUILD_TESTS)
  enable_testing()
  add_executable(test_util tests/test_util.cpp)
  target_link_libraries(test_util PRIVATE bathycore::util)
  # --gros (fichier > 4 Gio) : lancé à part (build.ps1 -Gros, CI des plateformes 32 bits)
  add_test(NAME util COMMAND test_util --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_util)

  add_executable(test_model tests/test_model.cpp)
  target_link_libraries(test_model PRIVATE bathycore::model)
  target_compile_definitions(test_model PRIVATE BATHYCORE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
  add_test(NAME model COMMAND test_model --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_model)

  # lecture croisée avec l'implémentation Python indépendante (tools/hbj.py)
  find_package(Python3 3.10 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME cross_python
      COMMAND ${Python3_EXECUTABLE} -I -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/cross_check.py
              --exe $<TARGET_FILE:test_model> --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_cross)
  elseif(BATHYCORE_REQUIRE_PYTHON)
    message(FATAL_ERROR "Python >= 3.10 introuvable : la lecture croisée « cross_python » est obligatoire")
  else()
    message(WARNING "Python >= 3.10 introuvable : essai de lecture croisée « cross_python » non lancé")
  endif()
  set_tests_properties(util model PROPERTIES TIMEOUT 300)
endif()
