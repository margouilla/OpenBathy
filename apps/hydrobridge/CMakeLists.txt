# HydroBridge_pi - acquisition et traitement des instruments pour OpenCPN
# Copyright (C) 2026 Marcaurelio Franzetti - GPL-2.0-or-later
#
# V0, étape 2 (tâche T01) : dépôt, bibliothèque hb_io (couche fichier MCAP) et ses essais.
# Pas encore de plugin ni de wxWidgets ; pas de règle d'installation.
cmake_minimum_required(VERSION 3.16)
project(HydroBridge_pi VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Type de compilation" FORCE)
endif()

option(HB_BUILD_TESTS "Essais des bibliothèques (sans OpenCPN)" ON)

if(MSVC)
  # OpenCPN 5.14 (Windows) livre une msvcp140.dll de 2017 (14.12), chargée en
  # premier dans le processus : sans cette macro, un std::mutex compilé avec un
  # Visual Studio récent plante au premier verrouillage.
  add_compile_definitions(_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
  add_compile_definitions(NOMINMAX _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)
  add_compile_options(/utf-8 /W3)
  # avertissements attendus : C4244 internes à MCAP (uint64_t -> size_t en 32 bits, tailles bornées)
elseif(UNIX)
  add_compile_definitions(_FILE_OFFSET_BITS=64)
  add_compile_options(-Wall -Wextra -Wno-psabi)
endif()

# ---- dépendance figée : MCAP C++ 2.2.0 (MIT, en-têtes seuls), voir deps/THIRD_PARTY.md
set(HB_MCAP_INCLUDE ${CMAKE_CURRENT_SOURCE_DIR}/deps/mcap-cpp-2.2.0/cpp/mcap/include)

# ---- code partagé : bathycore, sous-module épinglé sur une étiquette (architecture § 8.1)
if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/extern/bathycore/CMakeLists.txt)
  message(FATAL_ERROR "sous-module extern/bathycore absent : git submodule update --init")
endif()
add_subdirectory(extern/bathycore)

# ---- hb_io : adaptateurs MCAP sur la couche de fichiers de bathycore::util
add_library(hb_io STATIC
  src/io/McapFile.h
  src/io/McapFile.cpp)
target_include_directories(hb_io PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/src
  ${HB_MCAP_INCLUDE})
target_link_libraries(hb_io PUBLIC bathycore::util)
# Règles MCAP (CLAUDE.md) : PUBLIC pour que tout fichier qui inclut MCAP les voie à l'identique.
#  - MCAP_PUBLIC vide : aucun symbole MCAP exporté par le futur plugin ;
#  - ni lz4 ni zstd (compression None dans les options d'écriture).
target_compile_definitions(hb_io PUBLIC
  MCAP_PUBLIC=
  MCAP_COMPRESSION_NO_LZ4
  MCAP_COMPRESSION_NO_ZSTD)
set_target_properties(hb_io PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---- essais
if(HB_BUILD_TESTS)
  enable_testing()
  add_executable(test_io tests/test_io.cpp)
  target_link_libraries(test_io PRIVATE hb_io)
  # fichiers temporaires dans le dossier de compilation, effacés à la fin (gardés en cas d'échec) ;
  # le cas « fichier > 4 Gio » (--gros) n'est pas lancé par ctest : build.ps1 -Gros
  add_test(NAME io COMMAND test_io --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_io)
  set_tests_properties(io PROPERTIES TIMEOUT 900)
endif()
