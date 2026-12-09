#!/bin/bash
# Installs LZ Transition Designer for DaVinci Resolve on macOS:
#  - Resolve script (Workspace > Scripts > LZ Transition Designer)
#  - lz_transition analysis/render tool
#  - VST3 + AU plugin for fine-tuning in Fairlight (if built)
# Usage: bash install-resolve.sh            (builds if needed)
set -euo pipefail
cd "$(dirname "$0")"
SUPPORT="$HOME/Library/Application Support/LZ/TransitionDesigner"
SCRIPTS="$HOME/Library/Application Support/Blackmagic Design/DaVinci Resolve/Fusion/Scripts/Utility"
CLI="${LZT_CLI:-}"
if [ -z "$CLI" ]; then
  for c in ./lz_transition ./build/lz_transition ./build-dsp/lz_transition; do [ -x "$c" ] && CLI="$c" && break; done
fi
if [ -z "$CLI" ]; then
  command -v cmake >/dev/null || { echo "CMake fehlt: brew install cmake"; exit 1; }
  cmake -S . -B build-dsp -DLZ_BUILD_PLUGIN=OFF -DCMAKE_BUILD_TYPE=Release >/dev/null
  cmake --build build-dsp --parallel 4 >/dev/null
  CLI=./build-dsp/lz_transition
fi
mkdir -p "$SUPPORT" "$SCRIPTS"
cp "$CLI" "$SUPPORT/lz_transition"
xattr -d com.apple.quarantine "$SUPPORT/lz_transition" 2>/dev/null || true
cp "resolve/LZ Transition Designer.py" "$SCRIPTS/"
for dir in VST3 AU:Components; do
  src_name="${dir%%:*}"; dst_name="${dir##*:}"
  for base in . build/LZTransitionDesigner_artefacts/Release; do
    src="$base/$src_name"
    if [ -d "$src" ]; then
      mkdir -p "$HOME/Library/Audio/Plug-Ins/$dst_name"
      cp -R "$src"/* "$HOME/Library/Audio/Plug-Ins/$dst_name/"
      xattr -dr com.apple.quarantine "$HOME/Library/Audio/Plug-Ins/$dst_name/LZ Transition Designer".* 2>/dev/null || true
      echo "Plugin: $HOME/Library/Audio/Plug-Ins/$dst_name"
      break
    fi
  done
done
command -v ffmpeg >/dev/null || [ -x /opt/homebrew/bin/ffmpeg ] || echo "Hinweis: ffmpeg fehlt – brew install ffmpeg"
echo "Fertig. In Resolve: Workspace > Scripts > LZ Transition Designer"
