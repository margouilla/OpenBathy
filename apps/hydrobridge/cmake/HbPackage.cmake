# OpenBathy - HydroBridge : archive pour un essai à la main, sans publication (T15)
# Copyright (C) 2026 Marcaurelio Franzetti - GPL-2.0-or-later
#
# cmake -DEXE=<hydrobridge> -DROOT=<dépôt> -DNAME=<nom de l'archive> -DBIN=<build> -DOUT=<dossier> -P HbPackage.cmake
#
# <NAME>/hydrobridge[.exe]          exécutable tel que compilé (signature ad hoc de macOS gardée : rien n'est modifié)
# <NAME>/LICENSE.txt                GPL v2
# <NAME>/SOURCE.txt                 adresse des sources et version (commit) exacte
# <NAME>/third-party/…              licences du code tiers inclus : MCAP C++ (MIT), CivetWeb (MIT), miniz (MIT) ;
#                                   SDK LZMA : domaine public (mention dans SOURCE.txt)
foreach(v EXE ROOT NAME BIN OUT)
  if(NOT DEFINED ${v})
    message(FATAL_ERROR "HbPackage.cmake : ${v} manquant")
  endif()
endforeach()
set(stage "${BIN}/package")
set(top "${stage}/${NAME}")
file(REMOVE_RECURSE "${stage}")
file(MAKE_DIRECTORY "${top}/third-party")
file(COPY "${EXE}" DESTINATION "${top}"
     FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
configure_file("${ROOT}/LICENSE" "${top}/LICENSE.txt" COPYONLY)
configure_file("${ROOT}/deps/mcap-cpp-2.2.0/LICENSE" "${top}/third-party/mcap-cpp-2.2.0-LICENSE.txt" COPYONLY)
configure_file("${ROOT}/deps/civetweb-1.16/LICENSE.md" "${top}/third-party/civetweb-1.16-LICENSE.md" COPYONLY)
configure_file("${ROOT}/deps/miniz-3.1.2/LICENSE" "${top}/third-party/miniz-3.1.2-LICENSE.txt" COPYONLY)
set(commit "")
find_package(Git QUIET)
if(GIT_FOUND)
  execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${ROOT}" rev-parse HEAD
                  OUTPUT_VARIABLE commit OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
endif()
file(WRITE "${top}/SOURCE.txt"
"${NAME}
HydroBridge is free software: GNU General Public License v2 or later (LICENSE.txt).
Source code: https://github.com/margouilla/OpenBathy (commit ${commit})
Third-party code: see third-party/ ; LZMA SDK (Igor Pavlov): public domain.
")
file(MAKE_DIRECTORY "${OUT}")
if(CMAKE_HOST_WIN32)
  set(arc "${OUT}/${NAME}.zip")
  set(fmt --format=zip)
  set(flags cf)
else()
  set(arc "${OUT}/${NAME}.tar.gz")
  set(fmt)
  set(flags czf)
endif()
file(REMOVE "${arc}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E tar ${flags} "${arc}" ${fmt} "${NAME}"
                WORKING_DIRECTORY "${stage}" RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "Création de l'archive impossible : ${arc}")
endif()
message(STATUS "Archive : ${arc}")
