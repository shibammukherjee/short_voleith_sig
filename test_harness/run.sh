#!/bin/sh
# Standalone check of the masked constraint system and key code with mocked field arithmetic.
# Usage: ./run.sh /path/to/faest-cpp
set -eu
SRC="$1"; HERE="$(cd "$(dirname "$0")" && pwd)"; B="$(mktemp -d)"
for f in quicksilver.hpp parameters.hpp constants.hpp crt_constants.hpp owf_proof_tools.hpp \
         owf_proof_masked.inc masked_prg.hpp aes_defs.hpp faest_keys.hpp faest_keys.inc \
         owf_proof.inc owf_proof.hpp; do cp "$SRC/$f" "$B/"; done
cp -r "$HERE"/* "$B/"
g++ -std=c++23 -O2 -mavx2 -I"$B" "$B/test_masked.cpp" -o "$B/test_masked" && "$B/test_masked"
