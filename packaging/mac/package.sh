#!/usr/bin/env bash
# macOS installer: LZ-Transition-Designer-macOS.dmg (Universal: Apple chip and Intel)
#
#   packaging/mac/package.sh <artefacts-dir> <lz_transition> <version> [out-dir]
#
# The DMG holds
#   - LZ Transition Designer.app        drag it to "Programme"/Applications
#   - Plugins und Resolve installieren.pkg
#       /Library/Audio/Plug-Ins/VST3/LZ Transition Designer.vst3
#       /Library/Audio/Plug-Ins/Components/LZ Transition Designer.component      (AU)
#       /Library/Application Support/LZ/TransitionDesigner/{lz_transition,ffmpeg}
#       /Library/Application Support/Blackmagic Design/DaVinci Resolve/Fusion/Scripts/Utility/LZ Transition Designer.py
#     A double click, one administrator password, no Terminal, no Homebrew: the Resolve script
#     finds lz_transition and the bundled LGPL ffmpeg there.
#
# Signing (lz-lizenz/docs/signierung.md), only when the secrets are set, never a failure without them:
#   MAC_CERT_P12_BASE64 + MAC_CERT_PASSWORD   Developer ID Application (and, if in the same .p12,
#                                             Developer ID Installer for the .pkg), hardened runtime
#   APPLE_API_KEY_P8_BASE64 + APPLE_API_KEY_ID + APPLE_API_ISSUER   notarization with notarytool
#   otherwise: ad hoc signed; the first start needs right click > Open (README).
set -euo pipefail
ART="${1:?artefacts dir}"; CLI="${2:?lz_transition}"; VERSION="${3:?version}"; OUT="${4:-dist}"
HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$(cd "$HERE/../.." && pwd)"
NAME="LZ Transition Designer"
FF="$ROOT/packaging/ffmpeg/darwin-universal/ffmpeg"
[[ -x "$FF" ]] || { echo "ffmpeg fehlt: packaging/ffmpeg-fetch.sh darwin-universal" >&2; exit 1; }
mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"
WORK="$(mktemp -d)"; trap 'rm -rf "$WORK"; [[ -n "${KEYCHAIN:-}" ]] && security delete-keychain "$KEYCHAIN" 2>/dev/null || true' EXIT

# ---- signing identities (optional)
APP_ID="-"; PKG_ID=""; NOTARY=()
if [[ -n "${MAC_CERT_P12_BASE64:-}" && -n "${MAC_CERT_PASSWORD:-}" ]]; then
  KEYCHAIN="$WORK/sign.keychain-db"; KPW="$(uuidgen)"
  printf '%s' "$MAC_CERT_P12_BASE64" | tr -d '[:space:]' | base64 --decode > "$WORK/cert.p12"
  security create-keychain -p "$KPW" "$KEYCHAIN"
  security set-keychain-settings -lut 21600 "$KEYCHAIN"
  security unlock-keychain -p "$KPW" "$KEYCHAIN"
  security import "$WORK/cert.p12" -k "$KEYCHAIN" -P "$MAC_CERT_PASSWORD" -T /usr/bin/codesign -T /usr/bin/productsign
  security set-key-partition-list -S apple-tool:,apple: -s -k "$KPW" "$KEYCHAIN" >/dev/null
  security list-keychains -d user -s "$KEYCHAIN" $(security list-keychains -d user | tr -d '"')
  APP_ID="$(security find-identity -v -p codesigning "$KEYCHAIN" | sed -n 's/.*"\(Developer ID Application:[^"]*\)".*/\1/p' | head -1)"
  PKG_ID="$(security find-identity -v "$KEYCHAIN" | sed -n 's/.*"\(Developer ID Installer:[^"]*\)".*/\1/p' | head -1)"
  [[ -n "$APP_ID" ]] || { echo "::warning::keine Developer ID Application in der .p12 – ad hoc"; APP_ID="-"; }
  echo "Signatur: ${APP_ID} / pkg: ${PKG_ID:-unsigniert}"
  if [[ "$APP_ID" != "-" && -n "${APPLE_API_KEY_P8_BASE64:-}" && -n "${APPLE_API_KEY_ID:-}" && -n "${APPLE_API_ISSUER:-}" ]]; then
    printf '%s' "$APPLE_API_KEY_P8_BASE64" | tr -d '[:space:]' | base64 --decode > "$WORK/AuthKey.p8"
    NOTARY=(--key "$WORK/AuthKey.p8" --key-id "$APPLE_API_KEY_ID" --issuer "$APPLE_API_ISSUER")
  fi
else
  echo "Signatur: ad hoc (keine Zertifikate)"
fi
sign() { # path [extra codesign args]
  if [[ "$APP_ID" == "-" ]]; then codesign --force --sign - "$1"
  else codesign --force --timestamp --options runtime --sign "$APP_ID" "$1"; fi
}
notarize() { # file → true if notarized and stapled
  [[ ${#NOTARY[@]} -gt 0 ]] || return 1
  # Log first, then grep: `… | tee | grep -q` closes the pipe on the first match and pipefail
  # turned Apple's "Accepted" into a failure, so nothing was stapled (v0.7.2).
  xcrun notarytool submit "$1" "${NOTARY[@]}" --wait --timeout 30m > "$WORK/notary.log" 2>&1 || true
  if grep -q 'status: Accepted' "$WORK/notary.log"; then
    xcrun stapler staple "$1" && xcrun stapler validate "$1" && return 0
    echo "::warning::$(basename "$1") notarisiert, aber das Ticket ließ sich nicht anheften"; return 1
  fi
  echo "::warning::Notarisierung von $(basename "$1") nicht angenommen"; cat "$WORK/notary.log"; return 1
}

# ---- app
APP="$WORK/dmg/$NAME.app"
mkdir -p "$WORK/dmg"
ditto "$ART/Standalone/$NAME.app" "$APP"
sign "$APP"
codesign --verify --deep --strict "$APP"

# ---- pkg: plugins, Resolve script, analysis tool, ffmpeg
P="$WORK/pkgroot"
SUP="$P/Library/Application Support/LZ/TransitionDesigner"
RES="$P/Library/Application Support/Blackmagic Design/DaVinci Resolve/Fusion/Scripts/Utility"
mkdir -p "$P/Library/Audio/Plug-Ins/VST3" "$P/Library/Audio/Plug-Ins/Components" "$SUP/Licenses" "$RES"
ditto "$ART/VST3/$NAME.vst3" "$P/Library/Audio/Plug-Ins/VST3/$NAME.vst3"
ditto "$ART/AU/$NAME.component" "$P/Library/Audio/Plug-Ins/Components/$NAME.component"
install -m 755 "$CLI" "$SUP/lz_transition"
install -m 755 "$FF" "$SUP/ffmpeg"
cp "$ROOT/resolve/$NAME.py" "$RES/"
cp -R "$ROOT/packaging/licenses/." "$SUP/Licenses/"
cp "$ROOT/packaging/ffmpeg/darwin-universal/"BUILD-INFO-*.txt "$SUP/Licenses/"
for f in "$SUP/lz_transition" "$SUP/ffmpeg" "$P/Library/Audio/Plug-Ins/VST3/$NAME.vst3" "$P/Library/Audio/Plug-Ins/Components/$NAME.component"; do sign "$f"; done
PKG="$WORK/dmg/Plugins und Resolve installieren.pkg"
xattr -cr "$P" # no AppleDouble ._ files (quarantine, provenance) in the payload
COPYFILE_DISABLE=1 pkgbuild --root "$P" --identifier de.zumpelars.transitiondesigner.plugins --version "$VERSION" --install-location / \
  --ownership recommended "$WORK/component.pkg"
productbuild --package "$WORK/component.pkg" "$WORK/unsigned.pkg"
if [[ -n "$PKG_ID" ]]; then productsign --timestamp --sign "$PKG_ID" "$WORK/unsigned.pkg" "$PKG"
else cp "$WORK/unsigned.pkg" "$PKG"; fi
[[ -n "$PKG_ID" ]] && notarize "$PKG" || true

# ---- read-me, DMG
xattr -cr "$WORK/dmg"
ln -s /Applications "$WORK/dmg/Programme"
cp "$HERE/LIESMICH.txt" "$WORK/dmg/LIESMICH.txt"
DMG="$OUT/LZ-Transition-Designer-macOS.dmg"
rm -f "$DMG"
hdiutil create -volname "$NAME $VERSION" -srcfolder "$WORK/dmg" -fs HFS+ -format UDZO -ov "$DMG"
if [[ "$APP_ID" != "-" ]]; then
  codesign --force --timestamp --sign "$APP_ID" "$DMG"
  # an unsigned .pkg inside would make the notary service reject the DMG
  if [[ -n "$PKG_ID" ]]; then notarize "$DMG" || true; else echo "::warning::kein Developer ID Installer – DMG nicht notarisiert"; fi
fi
hdiutil verify "$DMG"
echo "→ $DMG ($(du -h "$DMG" | cut -f1))"
