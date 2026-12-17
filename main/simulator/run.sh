#!/bin/zsh
# Build and launch the interactive SDL2 carcomputer simulator.

set -e
cd "$(dirname "$0")"
mkdir -p build
cd build
cmake -DBUILD_SIMULATOR=ON ../..
make
./carcomputer_sim
