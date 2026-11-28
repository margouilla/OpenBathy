# Essai MCAP pour HydroBridge (contrat C1) : compilation avec la chaîne d'OpenCPN.
cmake_minimum_required(VERSION 3.16)
project(hb_mcap_essai LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
  # Même réglage que PersonalDepth : OpenCPN 5.14 livre une msvcp140.dll de 2017
  # (14.12) ; sans cette macro, un std::mutex de VS 2022 17.10+ plante au premier
  # verrouillage. La bibliothèque MCAP n'utilise ni fil ni mutex ; la macro est
  # gardée pour que l'essai soit compilé exactement comme le plugin.
  add_compile_definitions(_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
  add_compile_options(/utf-8 /W3)
  add_compile_definitions(_USE_MATH_DEFINES NOMINMAX _CRT_SECURE_NO_WARNINGS)
  # avertissements restants attendus : C4244 dans MCAP (uint64_t -> size_t en 32 bits, tailles bornées)
elseif(UNIX)
  add_compile_definitions(_FILE_OFFSET_BITS=64)
  add_compile_options(-Wall -Wextra -Wno-psabi)
endif()

add_executable(hb_mcap_essai hb_mcap_essai.cpp)
target_include_directories(hb_mcap_essai PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/../../../deps/mcap-cpp-2.2.0/cpp/mcap/include)
