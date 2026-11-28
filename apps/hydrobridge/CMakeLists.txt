# OpenBathy - HydroBridge : acquisition et traitement des instruments (application autonome, 64 bits)
# Copyright (C) 2026 Marcaurelio Franzetti - GPL-2.0-or-later
#
# Pour l'instant : bibliothèque hb_io (couche fichier du brut MCAP) et ses essais. Construit depuis le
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

# ---- hb_io : adaptateurs MCAP sur la couche de fichiers de bathycore::util
add_library(hb_io STATIC
  src/io/McapFile.h
  src/io/McapFile.cpp)
target_include_directories(hb_io PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_include_directories(hb_io SYSTEM PUBLIC ${HB_MCAP_INCLUDE})
target_link_libraries(hb_io PUBLIC bathycore::util)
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

# ---- essais
if(HB_BUILD_TESTS)
  add_executable(test_io ${OPENBATHY_ROOT}/tests/hydrobridge/test_io.cpp)
  target_link_libraries(test_io PRIVATE hb_io)
  # fichiers temporaires dans le dossier de compilation, effacés à la fin (gardés en cas d'échec) ;
  # le cas « fichier > 4 Gio » (--gros) n'est pas lancé par ctest : build.ps1 -Gros
  add_test(NAME hydrobridge_io COMMAND test_io --dir ${CMAKE_CURRENT_BINARY_DIR}/tmp_io)
  set_tests_properties(hydrobridge_io PROPERTIES TIMEOUT 900)
endif()
