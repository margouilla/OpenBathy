#!/bin/sh
# Compilation de pd_probe (sans wxWidgets) : sh tools/probe/build.sh [sortie]
# Code tiers de deps/ (SQLite, miniz, SDK LZMA) et bathycore::util (libs/util), comme la cible pd_core.
set -e
cd "$(dirname "$0")/../.."
R=../..
OUT=${1:-pd_probe}
OBJ=${OBJ:-$HOME/probe-obj}; mkdir -p $OBJ
for f in $R/deps/sqlite-3.38.2/sqlite3.c $R/deps/miniz-3.1.2/miniz.c $R/deps/lzma-26.06/*.c; do
  o=$OBJ/$(basename "$f" .c).o
  [ -f "$o" ] || gcc -O2 -w -c "$f" -o "$o" -DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_OMIT_DEPRECATED \
    -DMINIZ_NO_STDIO -DMINIZ_NO_TIME -DMINIZ_NO_ARCHIVE_APIS -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES
done
mkdir -p $OBJ/gen
echo '0x7b,0x7d,' > $OBJ/gen/CatalogBuiltin.inc  # catalogue intégré vide : pd_probe ne s'en sert pas
g++ -std=c++17 -O2 -DNDEBUG -D_FILE_OFFSET_BITS=64 -o "$OUT" tools/probe/pd_probe.cpp src/core/*.cpp $R/libs/util/src/*.cpp \
  $OBJ/*.o -Isrc -I$R/libs/util/include -I$R/deps/sqlite-3.38.2 -I$R/deps/miniz-3.1.2 -I$R/deps/lzma-26.06 -I$OBJ/gen \
  -DMINIZ_NO_STDIO -DMINIZ_NO_TIME -DMINIZ_NO_ARCHIVE_APIS -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES -lpthread -ldl
