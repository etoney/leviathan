#!/usr/bin/env bash
# Builds Leviathan's own installer for macOS: Leviathan-v<version>-macOS-installer.pkg
# Run on macOS after the Release build (VST3 and AU targets; there is no standalone app). Usage: bash installer/mac/build.sh
# Leviathan ships on its own: it is NOT part of the CDMC_master_system_installer (that one is only the Mix System).
set -euo pipefail
cd "$(dirname "$0")/../.."
VER=$(sed -n 's/^project(LEVIATHAN VERSION \([0-9.]*\)).*/\1/p' CMakeLists.txt)
R=build/Leviathan_artefacts/Release
OUT="Leviathan-v${VER}-macOS-installer.pkg"
APPDIR="Applications/Castle Danger Music Company"
B=build-installer
for b in "$R/VST3/Leviathan.vst3" "$R/AU/Leviathan.component"; do
  [ -d "$b" ] || { echo "::error::$b is missing: build Leviathan_VST3 and Leviathan_AU first"; exit 1; }
done
rm -rf build-installer && mkdir -p "$B/pkgs" "$B/resources"
sed "s/@VERSION@/$VER/g" installer/mac/resources/welcome.html > "$B/resources/welcome.html"
cp installer/mac/resources/conclusion.html "$B/resources/"
cp LICENSE.txt "$B/resources/license.txt"

choices=""; outline=""; refs=""
add_component () {   # id title description root [required]
  local id="$1" title="$2" desc="$3" root="$4" required="${5:-no}"
  local plist="$B/$id.plist" scripts="$B/scripts-$id" pid="com.castledanger.leviathan.$id"
  xattr -cr "$root" 2>/dev/null || true
  # bundles must install where we say, not wherever an older copy happens to sit
  pkgbuild --analyze --root "$root" "$plist" >/dev/null
  i=0; while /usr/libexec/PlistBuddy -c "Print :$i" "$plist" >/dev/null 2>&1; do
    /usr/libexec/PlistBuddy -c "Set :$i:BundleIsRelocatable false" "$plist" 2>/dev/null \
      || /usr/libexec/PlistBuddy -c "Add :$i:BundleIsRelocatable bool false" "$plist"
    i=$((i+1)); done
  mkdir -p "$scripts"
  {
    echo '#!/bin/bash'
    # clear the download (quarantine) flag on exactly what this component installed
    (cd "$root" && find . -maxdepth 6 \( -name "*.vst3" -o -name "*.component" -o -name "*.app" -o -name "*.txt" \) -prune -print) \
      | sed 's|^\./||' | while read -r p; do
      echo "/usr/bin/xattr -dr com.apple.quarantine \"/$p\" 2>/dev/null"
    done
    if [ "$id" = plugins ]; then
      # a hand-installed copy in the user's own plug-in folders would show up twice in the DAW: move it aside
      cat <<'SH'
U=$(/usr/bin/stat -f %Su /dev/console 2>/dev/null)
H=$(/usr/bin/dscl . -read "/Users/$U" NFSHomeDirectory 2>/dev/null | /usr/bin/awk '{print $2}')
if [ -n "$U" ] && [ "$U" != root ] && [ -n "$H" ] && [ -d "$H" ]; then
  OLD="$H/Library/Audio/Plug-Ins Disabled/Castle Danger (older copies)"
  STAMP=$(/bin/date +%Y-%m-%d_%H%M%S)
  for f in "$H/Library/Audio/Plug-Ins/VST3/Leviathan.vst3" "$H/Library/Audio/Plug-Ins/Components/Leviathan.component"; do
    [ -e "$f" ] || continue
    /bin/mkdir -p "$OLD/$STAMP" && /bin/mv "$f" "$OLD/$STAMP/"
  done
  [ -d "$H/Library/Audio/Plug-Ins Disabled" ] && /usr/sbin/chown -R "$U" "$H/Library/Audio/Plug-Ins Disabled"
fi
/usr/bin/killall -9 AudioComponentRegistrar 2>/dev/null
SH
    fi
    echo 'exit 0'
  } > "$scripts/postinstall"
  chmod +x "$scripts/postinstall"
  pkgbuild --root "$root" --component-plist "$plist" --scripts "$scripts" --identifier "$pid" \
           --version "$VER" --install-location / "$B/pkgs/$id.pkg" >/dev/null
  local enabled="true"; [ "$required" = yes ] && enabled="false"
  outline+="        <line choice=\"$id\"/>"$'\n'
  choices+="    <choice id=\"$id\" title=\"$title\" description=\"$desc\" start_selected=\"true\" enabled=\"$enabled\"><pkg-ref id=\"$pid\"/></choice>"$'\n'
  refs+="    <pkg-ref id=\"$pid\" version=\"$VER\" onConclusion=\"none\">$id.pkg</pkg-ref>"$'\n'
  echo "  $title $VER"
}

root="$B/root-plugins"
mkdir -p "$root/Library/Audio/Plug-Ins/VST3" "$root/Library/Audio/Plug-Ins/Components"
cp -R "$R/VST3/Leviathan.vst3" "$root/Library/Audio/Plug-Ins/VST3/"
cp -R "$R/AU/Leviathan.component" "$root/Library/Audio/Plug-Ins/Components/"
add_component plugins "Leviathan plug-ins" "Leviathan $VER as VST3 and Audio Unit, universal (Apple Silicon and Intel)." "$root" yes

root="$B/root-guides"; mkdir -p "$root/$APPDIR/Guides"
cp controls.txt "$root/$APPDIR/Guides/Leviathan - controls.txt"
cp THIRD-PARTY-NOTICES.txt "$root/$APPDIR/Guides/Leviathan - third-party notices.txt"
add_component guides "Guides" "What every Leviathan knob and button does, plus licenses and credits." "$root" yes

cat > "$B/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Castle Danger Music Company: Leviathan $VER</title>
    <organization>com.castledanger</organization>
    <welcome file="welcome.html" mime-type="text/html"/>
    <license file="license.txt"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64" rootVolumeOnly="true"/>
    <domains enable_localSystem="true"/>
    <volume-check><allowed-os-versions><os-version min="11.0"/></allowed-os-versions></volume-check>
    <choices-outline>
$outline    </choices-outline>
$choices$refs</installer-gui-script>
XML
SIGN=()   # Developer ID Installer signature, only when installer/mac/sign.sh ran (Apple secrets set)
if [ -f build-sign/installer-identity ]; then
  SIGN=(--sign "$(cat build-sign/installer-identity)" --keychain "$(cat build-sign/keychain)" --timestamp)
fi
productbuild --distribution "$B/distribution.xml" --resources "$B/resources" --package-path "$B/pkgs" ${SIGN[@]+"${SIGN[@]}"} "$OUT"
echo "$OUT" > "$B/pkg-name.txt"
ls -la "$OUT"
