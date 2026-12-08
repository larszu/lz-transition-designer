#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
if ! command -v cmake >/dev/null; then
  echo 'Install CMake first: brew install cmake'
  exit 1
fi
if ! xcode-select -p >/dev/null 2>&1; then
  echo 'Install Xcode command line tools: xcode-select --install'
  exit 1
fi
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
printf '\nBuild output: %s\n' "$PWD/build/LZTransitionDesigner_artefacts/Release"
