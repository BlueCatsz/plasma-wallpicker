#!/usr/bin/env bash
set -euo pipefail

PREFIX="${1:-$HOME/.local}"
BUILD_DIR="build"

cmake -S . -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX"
cmake --build "$BUILD_DIR"
cmake --install "$BUILD_DIR"

echo "Installed plasma-wallpicker -> $PREFIX/bin/plasma-wallpicker"
