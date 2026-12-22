#!/usr/bin/env bash
# Fetches the LGPL ffmpeg build the Resolve script uses (decoding the music of the timeline).
# Built in larszu/lz-scopes (scripts/ffmpeg-build/build.sh, LZS_FFMPEG_LICENSE=lgpl): no
# --enable-gpl, no x264/x265, no nonfree. Every download is checked against packaging/ffmpeg.sha256.
#
#   packaging/ffmpeg-fetch.sh darwin-universal   → packaging/ffmpeg/darwin-universal/ffmpeg (lipo of arm64 + x64)
#   packaging/ffmpeg-fetch.sh win32-x64          → packaging/ffmpeg/win32-x64/ffmpeg.exe
set -euo pipefail
cd "$(dirname "$0")"
REL="ffmpeg-9.0.2-lgpl1"
BASE="https://github.com/larszu/lz-scopes/releases/download/$REL"
sha() { if command -v sha256sum >/dev/null; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi; }
get() { # target → unpacked folder
  local zip="$REL-$1.zip" dir="ffmpeg/cache/$1"
  mkdir -p ffmpeg/cache
  [[ -f "ffmpeg/cache/$zip" ]] || curl -fsSL --retry 4 -o "ffmpeg/cache/$zip" "$BASE/$zip"
  local want; want="$(grep " $zip\$" ffmpeg.sha256 | cut -d' ' -f1)"
  [[ -n "$want" && "$(sha "ffmpeg/cache/$zip")" == "$want" ]] || { echo "SHA-256 $zip stimmt nicht" >&2; rm -f "ffmpeg/cache/$zip"; exit 1; }
  rm -rf "$dir"; mkdir -p "$dir"
  if command -v unzip >/dev/null; then unzip -q -o "ffmpeg/cache/$zip" -d "$dir"; else 7z x -y -o"$dir" "ffmpeg/cache/$zip" >/dev/null; fi
  # only the configure line: the source table names licences like "GPL (with --enable-gpl)"
  grep -q '^configuration:' "$dir/BUILD-INFO.txt" || { echo "$zip: BUILD-INFO ohne configure-Zeile" >&2; exit 1; }
  if grep '^configuration:' "$dir/BUILD-INFO.txt" | grep -Eq -- '--enable-(gpl|nonfree|libx264|libx265)'; then echo "$zip ist kein LGPL-Bau" >&2; exit 1; fi
}
for t in "$@"; do
  out="ffmpeg/$t"; rm -rf "$out"; mkdir -p "$out"
  case "$t" in
    darwin-universal)
      get darwin-arm64; get darwin-x64
      lipo -create ffmpeg/cache/darwin-arm64/ffmpeg ffmpeg/cache/darwin-x64/ffmpeg -output "$out/ffmpeg"
      cp ffmpeg/cache/darwin-arm64/BUILD-INFO.txt "$out/BUILD-INFO-arm64.txt"
      cp ffmpeg/cache/darwin-x64/BUILD-INFO.txt "$out/BUILD-INFO-x64.txt" ;;
    win32-x64)
      get win32-x64
      cp ffmpeg/cache/win32-x64/ffmpeg.exe ffmpeg/cache/win32-x64/BUILD-INFO.txt "$out/" ;;
    *) echo "unbekanntes Ziel $t" >&2; exit 1 ;;
  esac
  echo "ffmpeg ($t) → packaging/$out"
done
