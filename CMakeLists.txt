# OpenBathy - chaîne libre de bathymétrie (instruments → HydroBridge → BathyView dans OpenCPN)
# Copyright (C) 2026 Marcaurelio Franzetti - GPL-2.0-or-later
#
# Un seul dépôt, une seule version, une seule CI (docs/architecture.md § 4) :
#   libs/              bibliothèques C++17 sans wxWidgets (toujours construites, essais compris)
#   apps/hydrobridge/  application HydroBridge : 64 bits seulement
#   plugins/bathyview/ plugin OpenCPN : plateformes d'OpenCPN (Windows x86, Linux, macOS, Raspberry Pi)
# Sous Windows, BathyView (x86, comme OpenCPN) et HydroBridge (x64) se construisent dans deux dossiers distincts
# (build.ps1 -Cible bathyview | hydrobridge).
cmake_minimum_required(VERSION 3.16)
project(OpenBathy VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Type de compilation" FORCE)
endif()
set(OPENBATHY_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
# exécutables (essais) et DLL Windows au même endroit : la msvcp140.dll d'OpenCPN se copie une seule fois
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
if(APPLE)
  # ld d'Xcode 15+ : « ignoring duplicate libraries » pour une bibliothèque statique liée par deux chemins
  # (ex. bathycore::util directement et par bathycore::model) ; ordre normal produit par CMake, sans effet
  add_link_options(-Wl,-no_warn_duplicate_libraries)
  # essais hydrobridge_macos et bathyview_macos (tools/check_macos_binary.py, T15) : architectures et macOS minimum
  # demandés à la compilation
  if(CMAKE_OSX_ARCHITECTURES)
    string(REPLACE ";" "," OB_MACOS_ARCHS "${CMAKE_OSX_ARCHITECTURES}")
  else()
    set(OB_MACOS_ARCHS ${CMAKE_HOST_SYSTEM_PROCESSOR})
  endif()
  set(OB_MACOS_MIN_ARGS)
  if(CMAKE_OSX_DEPLOYMENT_TARGET)
    set(OB_MACOS_MIN_ARGS --min-macos ${CMAKE_OSX_DEPLOYMENT_TARGET})
  endif()
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(_ob_64 ON)
else()
  set(_ob_64 OFF)
endif()
option(OPENBATHY_LIBS_TESTS "Essais des bibliothèques (libs/)" ON)
option(OPENBATHY_HYDROBRIDGE "Construire HydroBridge (64 bits seulement)" ${_ob_64})
option(OPENBATHY_BATHYVIEW "Construire BathyView (plugin OpenCPN ; wxWidgets requis pour le plugin)" ON)
option(OPENBATHY_REQUIRE_PYTHON "Erreur si Python >= 3.10 manque (essais Python obligatoires, CI)" OFF)
option(OPENBATHY_SANITIZE "Essais avec AddressSanitizer et UndefinedBehaviorSanitizer (GCC, Clang ; pas pour un paquet)" OFF)

# ASan + UBSan (docs/essais-locaux.md) : tout le code, tiers compris, pour que les vérifications d'ASan voient les
# deux côtés d'un appel. Erreurs UBSan récupérables : l'arrêt est demandé à l'exécution (UBSAN_OPTIONS
# halt_on_error=1, posé par tools/essais-wsl.sh), ce qui permet les suppressions du code tiers
# (tools/sanitize/ubsan.supp) ; sans cette variable, un message seulement.
# Le plugin ainsi construit ne se charge pas dans un OpenCPN ordinaire : essais seulement.
if(OPENBATHY_SANITIZE)
  if(MSVC OR NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    message(FATAL_ERROR "OPENBATHY_SANITIZE : GCC ou Clang seulement (MSVC n'a pas UBSan)")
  endif()
  set(_ob_san -fsanitize=address,undefined -fno-omit-frame-pointer)
  add_compile_options(${_ob_san})
  add_link_options(${_ob_san})
  message(STATUS "OpenBathy : essais avec ASan et UBSan")
endif()

enable_testing()

add_subdirectory(libs)

if(OPENBATHY_HYDROBRIDGE)
  if(NOT _ob_64)
    message(FATAL_ERROR "HydroBridge se construit en 64 bits seulement (architecture § 4) : -DOPENBATHY_HYDROBRIDGE=OFF")
  endif()
  add_subdirectory(apps/hydrobridge)
endif()

if(OPENBATHY_BATHYVIEW)
  add_subdirectory(plugins/bathyview)
endif()
