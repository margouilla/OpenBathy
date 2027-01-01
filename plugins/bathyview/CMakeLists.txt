# OpenBathy - BathyView : plugin OpenCPN (constitution de la base et affichage), parti de BathyView_pi.
# Construit depuis le CMakeLists.txt de la racine (OPENBATHY_ROOT).
project(BathyView_pi VERSION 0.1.0 LANGUAGES C CXX)

if(MSVC)
  # OpenCPN 5.14 (Windows) livre une msvcp140.dll de 2017 (14.12), chargée en
  # priorité : sans cette macro, un std::mutex compilé avec Visual Studio
  # 2022 17.10+ plante au premier verrouillage (rupture d'ABI de Microsoft).
  # OpenCPN 5.15 (64 bits) n'en livre pas : celle du système, de version
  # inconnue, donc macro gardée dans les deux cas.
  add_compile_definitions(_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
endif()

# Cible par défaut du paquet = système de compilation (à préciser si besoin
# avec -DPD_TARGET=… -DPD_TARGET_VERSION=… -DPD_TARGET_ARCH=…)
function(pd_default_target out_t out_v out_a)
  if(WIN32)
    # OpenCPN 5.14 : 32 bits, wxWidgets 3.2 ; OpenCPN 5.15 et suivants : 64 bits, wxWidgets 3.4
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
      set(t msvc-64)
    else()
      set(t msvc-wx32)
    endif()
    set(v 10)
    set(a x86_64)
  elseif(APPLE)
    set(t darwin-wx32)
    set(v 10)
    set(a "arm64;x86_64")
    if(CMAKE_OSX_ARCHITECTURES AND NOT CMAKE_OSX_ARCHITECTURES MATCHES ";")
      set(a "${CMAKE_OSX_ARCHITECTURES}")
    endif()
  else()
    set(id linux)
    set(v "")
    if(EXISTS /etc/os-release)
      file(STRINGS /etc/os-release _id REGEX "^ID=")
      file(STRINGS /etc/os-release _ver REGEX "^VERSION_ID=")
      string(REGEX REPLACE "^ID=\"?([^\"]*)\"?$" "\\1" id "${_id}")
      string(REGEX REPLACE "^VERSION_ID=\"?([^\"]*)\"?$" "\\1" v "${_ver}")
    endif()
    if(NOT id STREQUAL "ubuntu")  # Debian, Raspberry Pi OS : version majeure
      string(REGEX REPLACE "\\..*$" "" v "${v}")
    endif()
    set(a "${CMAKE_SYSTEM_PROCESSOR}")
    if(a MATCHES "^(aarch64|arm64)$")
      set(a arm64)
    elseif(a MATCHES "^arm")
      set(a armhf)
    elseif(a MATCHES "^(AMD64|amd64)$")
      set(a x86_64)
    endif()
    set(t "${id}-${a}")
  endif()
  set(${out_t} "${t}" PARENT_SCOPE)
  set(${out_v} "${v}" PARENT_SCOPE)
  set(${out_a} "${a}" PARENT_SCOPE)
endfunction()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(PD_WITH_GDAL   "Lecture GeoTIFF/BAG/NetCDF via GDAL" ON)
option(PD_BUILD_TESTS "Tests du cœur (sans OpenCPN)" ON)
option(PD_BUILD_PLUGIN "Construire le plugin (wxWidgets requis)" ON)
set(OCPN_API_DIR "" CACHE PATH
    "Dossier contenant ocpn_plugin.h + CMakeLists.txt (opencpn-libs/api-21). Vide = téléchargement")

# Réglages communs (CLAUDE.md, règles techniques) ; 0 avertissement dans notre code, bloquant en CI
if(MSVC)
  add_compile_options(/utf-8 /W3)
  add_compile_definitions(_USE_MATH_DEFINES NOMINMAX _CRT_SECURE_NO_WARNINGS)
elseif(UNIX)
  add_compile_definitions(_FILE_OFFSET_BITS=64)  # fichiers > 2 Go en 32 bits (armhf)
  add_compile_options(-Wall -Wextra -Wno-psabi)
endif()

# ------------------------------------------------- code tiers (deps/)
# SQLite (domaine public) : base de bathymétrie. Compression, JSON, SHA-256, archives : bathycore::util.
add_library(pd_thirdparty STATIC ${OPENBATHY_ROOT}/deps/sqlite-3.38.2/sqlite3.c)
target_include_directories(pd_thirdparty SYSTEM PUBLIC ${OPENBATHY_ROOT}/deps/sqlite-3.38.2)
target_compile_definitions(pd_thirdparty PUBLIC
  SQLITE_THREADSAFE=1 SQLITE_OMIT_LOAD_EXTENSION SQLITE_OMIT_DEPRECATED)
# symboles cachés partout : BathyView doit pouvoir être chargé avec PersonalDepth (même code, autres versions)
set_target_properties(pd_thirdparty PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
if(MSVC)
  target_compile_options(pd_thirdparty PRIVATE /W0)
else()
  target_compile_options(pd_thirdparty PRIVATE -w)
endif()

# ---------------------------------------------------------------- cœur
add_library(pd_core STATIC
  src/core/PointCloud.cpp src/core/BathyGrid.cpp src/core/ColorRamp.cpp
  src/core/Soundings.cpp src/core/BathyLayer.cpp src/core/Contours.cpp
  src/core/Projection.cpp src/core/VerticalRef.cpp src/core/Triangulate.cpp
  src/core/TideFES.cpp src/core/GeoGrid.cpp src/core/Datum.cpp src/core/LandMask.cpp
  src/core/TileCodec.cpp src/core/BathyDb.cpp src/core/Lang.cpp
  src/core/WaterLevel.cpp src/core/SurveyShape.cpp src/core/Tracks.cpp src/core/Shoreline.cpp
  src/core/GeoTiff.cpp src/core/Imagery.cpp src/core/SideScan.cpp
  src/core/Refmar.cpp src/core/TideGauge.cpp src/core/NoaaCoops.cpp src/core/NewZealand.cpp src/core/Catalog.cpp
  src/core/NetCdf.cpp src/core/NcConvert.cpp src/core/TideUnits.cpp src/core/LiveGrid.cpp
  src/core/HbjCloud.cpp src/core/BottomLayers.cpp src/core/LiveCursor.cpp src/core/FileImport.cpp
  src/core/SpikeFilter.cpp src/core/SoundingEdits.cpp src/core/Contacts.cpp
  src/core/NightColors.cpp src/core/SurveyExport.cpp src/core/SurveyCard.cpp)
target_include_directories(pd_core PUBLIC src)
# catalogue des données externes intégré (data/catalog.json -> tableau d'octets)
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/data/catalog.json PD_CATALOG_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," PD_CATALOG_HEX "${PD_CATALOG_HEX}")
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/generated/CatalogBuiltin.inc "${PD_CATALOG_HEX}\n")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/data/catalog.json)
target_include_directories(pd_core PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
# Triangulation (delaunator) : pas de fusion multiplication-addition (FMA,
# active par défaut sur ARM) dans les tests géométriques ; conversions netCDF :
# mêmes arrondis que les scripts Python (numpy)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  set_source_files_properties(src/core/Triangulate.cpp src/core/NcConvert.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
endif()
set_target_properties(pd_core PROPERTIES POSITION_INDEPENDENT_CODE ON
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
find_package(Threads REQUIRED)
target_link_libraries(pd_core PUBLIC Threads::Threads pd_thirdparty bathycore::util bathycore::model bathycore::sonar bathycore::geo)

if(PD_WITH_GDAL)
  find_package(GDAL QUIET)
  if(GDAL_FOUND)
    target_link_libraries(pd_core PUBLIC GDAL::GDAL)
    target_compile_definitions(pd_core PUBLIC PD_HAVE_GDAL)
    message(STATUS "BathyView : GDAL activé")
  else()
    message(STATUS "BathyView : GDAL absent -> XYZ, ASC et LandXML seulement")
  endif()
endif()

if(PD_BUILD_TESTS)
  enable_testing()
  add_executable(test_core ${OPENBATHY_ROOT}/tests/bathyview/test_core.cpp ${OPENBATHY_ROOT}/tests/bathyview/peak_memory.cpp)
  target_link_libraries(test_core PRIVATE pd_core bathycore::c2)
  target_compile_definitions(test_core PRIVATE PD_TEST_DATA="${OPENBATHY_ROOT}/tests/bathyview/data")
  target_include_directories(test_core PRIVATE ${OPENBATHY_ROOT}/tests/libs)  # sonar_synth.h (journaux synthétiques)
  add_test(NAME bathyview_core COMMAND test_core 400000)
  # un blocage (ex. boucle sans fin de la triangulation) fait échouer le test
  # au lieu de tenir la compilation des heures ; PD_TEST_LIGHT=1 : version
  # allégée (émulation armhf)
  set_tests_properties(bathyview_core PROPERTIES TIMEOUT 1200)
endif()

# --------------------------------------------------------------- plugin
if(PD_BUILD_PLUGIN)
  find_package(wxWidgets COMPONENTS core base gl QUIET)
  find_package(OpenGL QUIET)
  if(NOT wxWidgets_FOUND OR NOT OPENGL_FOUND)
    message(WARNING "wxWidgets/OpenGL introuvables : seul le cœur est construit")
  else()
    include(${wxWidgets_USE_FILE})
    if(OCPN_API_DIR)
      set(PD_OCPN_API_DIR ${OCPN_API_DIR})
      add_subdirectory(${OCPN_API_DIR} ${CMAKE_BINARY_DIR}/ocpn-api)
    else()
      include(FetchContent)
      FetchContent_Declare(opencpn_libs
        GIT_REPOSITORY https://github.com/OpenCPN/opencpn-libs.git
        GIT_TAG main GIT_SHALLOW TRUE)
      FetchContent_GetProperties(opencpn_libs)
      if(NOT opencpn_libs_POPULATED)
        FetchContent_Populate(opencpn_libs)
      endif()
      set(PD_OCPN_API_DIR ${opencpn_libs_SOURCE_DIR}/api-21)
      add_subdirectory(${PD_OCPN_API_DIR} ${CMAKE_BINARY_DIR}/ocpn-api)
    endif()
    # API d'OpenCPN réellement exigée (metadata.xml <api-version>) : 1.21 = OpenCPN 5.14.0 et suivants
    # (GetHostApi, HostApi121 : marée d'OpenCPN). OpenCPN 5.12 (API 1.16 à 1.20) refuse alors le paquet au lieu
    # d'échouer au chargement. Contrôlée par l'essai bathyview_symbols (d'après les en-têtes api-NN).
    set(PD_API_VERSION 1.21)

    # avis de licence du code tiers (miniz, CivetWeb, delaunator-cpp : MIT) : paquet et installation (A-VALIDER Q18)
    set(PD_NOTICES ${CMAKE_CURRENT_BINARY_DIR}/third-party-licenses.txt)
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/PdNotices.cmake)
    add_library(BathyView_pi SHARED
      src/BathyView_pi.cpp src/BathyRenderer.cpp src/BathyDialog.cpp src/ImportDialog.cpp src/DataDialog.cpp src/TideChart.cpp src/TextFormatDialog.cpp
      src/WaterLevelDialog.cpp src/ExternalDataDialog.cpp src/GaugeDialog.cpp src/GaugeManager.cpp
      src/SoundingEditDialog.cpp src/ContactDialog.cpp src/NightWindows.cpp
      src/ExportDialog.cpp src/SurveyCardDialog.cpp)
    target_link_libraries(BathyView_pi PRIVATE pd_core bathycore::c2 ocpn::api
                          ${wxWidgets_LIBRARIES} OpenGL::GL)
    # seuls create_pi et destroy_pi sont exportés (DECL_EXP)
    set_target_properties(BathyView_pi PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
    if(UNIX)
      # wxWidgets sans assertions (wxDEBUG_LEVEL=0) : OpenCPN pour macOS livre un wxWidgets compilé ainsi
      # (--disable-debug_flag), sans wxTheAssertHandler, wxOnAssert, wxTrap… : un plugin qui les demande n'est
      # pas chargé (T15). Linux : sans effet sur le wxWidgets des distributions (niveau 1), qui accepte un
      # plugin de niveau 0 ; vaut aussi pour un OpenCPN lié à un wxWidgets compilé sans assertions.
      # Windows : inchangé (les DLL wxWidgets d'OpenCPN ont ces symboles).
      target_compile_definitions(BathyView_pi PRIVATE wxDEBUG_LEVEL=0)
    endif()
    if(PD_BUILD_TESTS)
      find_package(Python3 3.10 COMPONENTS Interpreter)
      if(Python3_Interpreter_FOUND)
        # délais jamais comptés par wxLongLong::ToLong (32 bits sous Windows : direct jamais rangé, 2026-12-18)
        add_test(NAME bathyview_time_diffs COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/check_time_diffs.py
                 ${CMAKE_CURRENT_SOURCE_DIR}/src)
        # coexistence avec PersonalDepth : aucun symbole du cœur, de bathycore, SQLite, miniz, LZMA ou CivetWeb exporté
        add_test(NAME bathyview_exports COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/check_exports.py
                 $<TARGET_FILE:BathyView_pi> --allow create_pi --allow destroy_pi --forbidden-only
                 --forbid "2pd|7catalog|5gauge|4noaa|6refmar|@pd@|@catalog@|@gauge@|@noaa@|@refmar@|sqlite3|BathyView|Bathy[A-Z]|^_?mg_|civetweb")
        if(UNIX)
          # symboles demandés à l'hôte (T15) : ni wxWidgets en mode débogage, ni information de type d'une classe
          # d'OpenCPN, rien hors de l'API visée ; <api-version> = API réellement exigée. Sans objet avec
          # OPENBATHY_SANITIZE : le plugin instrumenté demande aussi les fonctions d'ASan et d'UBSan
          if(NOT OPENBATHY_SANITIZE)
            add_test(NAME bathyview_symbols COMMAND ${Python3_EXECUTABLE} -I -B
                     ${OPENBATHY_ROOT}/tools/check_host_symbols.py $<TARGET_FILE:BathyView_pi> --api-dir ${PD_OCPN_API_DIR}
                     --metadata ${CMAKE_CURRENT_BINARY_DIR}/metadata.xml)
          endif()
          # essai de l'essai : bibliothèque qui reproduit les défauts de PersonalDepth beta.15 sous macOS
          add_library(bathyview_symbols_defaut SHARED ${OPENBATHY_ROOT}/tests/bathyview/symbols_defaut.cpp)
          target_link_libraries(bathyview_symbols_defaut PRIVATE ocpn::api ${wxWidgets_LIBRARIES})
          if(APPLE)
            target_link_options(bathyview_symbols_defaut PRIVATE -undefined dynamic_lookup)
          endif()
          file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/symbols_defaut_metadata.xml
               "<plugin version=\"1\"><api-version>1.18</api-version></plugin>\n")
          add_test(NAME bathyview_symbols_defaut COMMAND ${Python3_EXECUTABLE} -I -B
                   ${OPENBATHY_ROOT}/tools/check_host_symbols.py $<TARGET_FILE:bathyview_symbols_defaut>
                   --api-dir ${PD_OCPN_API_DIR} --metadata ${CMAKE_CURRENT_BINARY_DIR}/symbols_defaut_metadata.xml
                   --expect wx-debug --expect typeinfo-hote --expect hors-api --expect api-annoncee)
        endif()
        if(APPLE)
          # bibliothèque du paquet darwin-wx32 : architectures, macOS minimum, wxWidgets pris dans OpenCPN.app,
          # signature ad hoc valide (après PdMacFixWx.cmake)
          add_test(NAME bathyview_macos COMMAND ${Python3_EXECUTABLE} -I -B ${OPENBATHY_ROOT}/tools/check_macos_binary.py
                   $<TARGET_FILE:BathyView_pi> --archs ${OB_MACOS_ARCHS} ${OB_MACOS_MIN_ARGS}
                   --allow @executable_path/../Frameworks/libwx_)
        endif()
      endif()
    endif()
    if(APPLE)
      # symboles OpenCPN résolus au chargement ; wxWidgets : celui d'OpenCPN.app
      target_link_options(BathyView_pi PRIVATE -undefined dynamic_lookup)
      target_compile_definitions(BathyView_pi PRIVATE GL_SILENCE_DEPRECATION)
      add_custom_command(TARGET BathyView_pi POST_BUILD
        COMMAND ${CMAKE_COMMAND} -DDYLIB=$<TARGET_FILE:BathyView_pi>
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/PdMacFixWx.cmake
        COMMAND codesign --force -s - $<TARGET_FILE:BathyView_pi>
        VERBATIM)
    endif()
    if(WIN32)
      set_target_properties(BathyView_pi PROPERTIES PREFIX "")
      install(TARGETS BathyView_pi RUNTIME DESTINATION plugins)
      install(FILES data/bathyview.svg DESTINATION plugins/BathyView_pi/data)
      install(DIRECTORY data/lang DESTINATION plugins/BathyView_pi/data)
      install(FILES ${PD_NOTICES} DESTINATION plugins/BathyView_pi/data)
    else()
      install(TARGETS BathyView_pi LIBRARY DESTINATION lib/opencpn)
      install(FILES data/bathyview.svg
              DESTINATION share/opencpn/plugins/BathyView_pi/data)
      install(DIRECTORY data/lang DESTINATION share/opencpn/plugins/BathyView_pi/data)
      install(FILES ${PD_NOTICES} DESTINATION share/opencpn/plugins/BathyView_pi/data)
    endif()

    # ------------------------------------- paquet pour OpenCPN (.tar.gz)
    # cmake --build build --target pd-package  ->  dist/BathyView-<version>_<cible>.tar.gz (ou PD_DIST_DIR)
    # La cible doit être celle de l'OpenCPN qui importera le paquet.
    pd_default_target(_t _tv _ta)
    set(PD_TARGET "${_t}" CACHE STRING "metadata.xml <target> (ex. debian-x86_64, darwin-wx32)")
    set(PD_TARGET_VERSION "${_tv}" CACHE STRING "metadata.xml <target-version> (ex. 12, 24.04, 10)")
    set(PD_TARGET_ARCH "${_ta}" CACHE STRING "metadata.xml <target-arch> (x86_64, arm64, armhf…)")
    set(PD_PRE "" CACHE STRING "suffixe de pré-version du paquet (ex. beta.4)")
    set(PD_DIST_DIR "${OPENBATHY_ROOT}/dist" CACHE PATH "dossier du paquet (essais locaux : hors du dépôt)")
    set(PD_VERSION "${PROJECT_VERSION}")
    if(PD_PRE)
      set(PD_VERSION "${PROJECT_VERSION}-${PD_PRE}")
    endif()
    configure_file(packaging/metadata.xml.in ${CMAKE_CURRENT_BINARY_DIR}/metadata.xml @ONLY)
    if(PD_TARGET MATCHES "^msvc")
      set(_layout msvc)
    elseif(PD_TARGET MATCHES "^darwin")
      set(_layout darwin)
    elseif(PD_TARGET MATCHES "^flatpak")
      set(_layout flatpak)
    else()
      set(_layout linux)
    endif()
    # Debian 13 : OpenCPN 5.14 (trixie-backports) annonce « 13 », la cible par défaut. « n/a » n'est annoncé que par
    # OpenCPN 5.10.2 (trixie), trop ancien pour BathyView, et par celui de Debian testing et sid. Pour un paquet
    # « n/a » demandé à la main, le nom du fichier prend la version majeure du système de compilation.
    set(_tvf "${PD_TARGET_VERSION}")
    if(_tvf STREQUAL "n/a" AND EXISTS /etc/os-release)
      file(STRINGS /etc/os-release _ver REGEX "^VERSION_ID=")
      if(_ver MATCHES "^VERSION_ID=\"?([0-9]+)")
        set(_tvf "${CMAKE_MATCH_1}")
      endif()
    endif()
    string(REPLACE "/" "-" _tvf "${_tvf}")
    if(_layout STREQUAL "darwin")
      set(_arch "universal")
      if(NOT PD_TARGET_ARCH MATCHES ";")
        set(_arch "${PD_TARGET_ARCH}")
      endif()
    else()
      set(_arch "${PD_TARGET_ARCH}")
    endif()
    if(_layout STREQUAL "msvc")
      # Windows : nom sans architecture, comme jusqu'à la beta.9 ; la cible
      # suffit (msvc-wx32 : 32 bits, msvc-64 : 64 bits), <target-arch> vaut
      # x86_64 dans les deux cas
      set(PD_PACKAGE_NAME "BathyView-${PD_VERSION}_${PD_TARGET}-${_tvf}")
    else()
      set(PD_PACKAGE_NAME "BathyView-${PD_VERSION}_${PD_TARGET}-${_tvf}-${_arch}")
    endif()
    add_custom_target(pd-package
      COMMAND ${CMAKE_COMMAND} -DLIB=$<TARGET_FILE:BathyView_pi> -DSRC=${CMAKE_CURRENT_SOURCE_DIR} -DLICENSE=${OPENBATHY_ROOT}/LICENSE
              -DNOTICES=${PD_NOTICES}
              -DBIN=${CMAKE_CURRENT_BINARY_DIR} -DNAME=${PD_PACKAGE_NAME} -DLAYOUT=${_layout}
              -DOUT=${PD_DIST_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/PdPackage.cmake
      DEPENDS BathyView_pi VERBATIM)
    message(STATUS "BathyView : paquet ${PD_PACKAGE_NAME} (cible ${PD_TARGET} ${PD_TARGET_VERSION} ${PD_TARGET_ARCH})")
  endif()
endif()
