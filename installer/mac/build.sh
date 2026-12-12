#!/usr/bin/env bash
# Builds Castle_Danger_Mix_System-macOS.pkg from stage/macOS (see stage.sh). Run on macOS, from installer/.
set -euo pipefail
OUT="Castle_Danger_Mix_System-macOS.pkg"
APPDIR="Applications/Castle Danger Music Company"
rm -rf build-mac && mkdir -p build-mac/pkgs build-mac/resources
cp mac/resources/* build-mac/resources/
cp LICENSE.txt build-mac/resources/license.txt

choices=""; outline=""; refs=""
add_choice () {   # id title description version [required]
  local id="$1" title="$2" desc="$3" ver="$4" required="${5:-no}" enabled="true"
  [ "$required" = "yes" ] && enabled="false"
  outline+="        <line choice=\"$id\"/>"$'\n'
  choices+="    <choice id=\"$id\" title=\"$title\" description=\"$desc\" start_selected=\"true\" enabled=\"$enabled\"><pkg-ref id=\"com.castledanger.mixsystem2.$id\"/></choice>"$'\n'
  refs+="    <pkg-ref id=\"com.castledanger.mixsystem2.$id\" version=\"$ver\" onConclusion=\"none\">$id.pkg</pkg-ref>"$'\n'
  echo "  $title $ver"
}
plugin_component () {   # id title description version root [required]
  local id="$1" root="$5" plist="build-mac/$1.plist" scripts="build-mac/scripts-$1"
  xattr -cr "$root" 2>/dev/null || true
  # bundles install where we say, not wherever an older copy happens to sit
  pkgbuild --analyze --root "$root" "$plist" >/dev/null
  i=0; while /usr/libexec/PlistBuddy -c "Print :$i" "$plist" >/dev/null 2>&1; do
    /usr/libexec/PlistBuddy -c "Set :$i:BundleIsRelocatable false" "$plist" 2>/dev/null \
      || /usr/libexec/PlistBuddy -c "Add :$i:BundleIsRelocatable bool false" "$plist"
    i=$((i+1)); done
  # clear the download flag on exactly what this component installed, and refresh the AU cache
  mkdir -p "$scripts"
  {
    echo '#!/bin/bash'
    (cd "$root" && find . -maxdepth 6 \( -name "*.vst3" -o -name "*.component" -o -name "*.txt" \) -prune -print) | sed 's|^\./||' | while read -r p; do
      echo "/usr/bin/xattr -dr com.apple.quarantine \"/$p\" 2>/dev/null"
    done
    echo '/usr/bin/killall -9 AudioComponentRegistrar 2>/dev/null'
    echo 'exit 0'
  } > "$scripts/postinstall"
  chmod +x "$scripts/postinstall"
  pkgbuild --root "$root" --component-plist "$plist" --scripts "$scripts" --identifier "com.castledanger.mixsystem2.$id" \
           --version "$4" --install-location / "build-mac/pkgs/$id.pkg" >/dev/null
  add_choice "$1" "$2" "$3" "$4" "${6:-no}"
}
script_component () {   # id title description version postinstall-script [payload root]
  local id="$1" scripts="build-mac/scripts-$1"
  mkdir -p "$scripts"
  cp "mac/overlord/$5" "$scripts/postinstall"; chmod +x "$scripts/postinstall"
  [ "$id" = claude ] && cp mac/overlord/connect-claude.js "$scripts/"
  if [ -n "${6:-}" ]; then
    pkgbuild --root "$6" --scripts "$scripts" --identifier "com.castledanger.mixsystem2.$id" --version "$4" \
             --install-location / "build-mac/pkgs/$id.pkg" >/dev/null
  else
    pkgbuild --nopayload --scripts "$scripts" --identifier "com.castledanger.mixsystem2.$id" --version "$4" \
             "build-mac/pkgs/$id.pkg" >/dev/null
  fi
  add_choice "$1" "$2" "$3" "$4"
}

while read -r dir ver name; do
  src="stage/macOS/$dir"
  desc=$(grep -v '^#' plugins.txt | awk -F'  +' -v d="$dir" '$1==d {print $4}' | sed 's/&/and/g')
  root="build-mac/root-$dir"
  mkdir -p "$root/Library/Audio/Plug-Ins/VST3" "$root/Library/Audio/Plug-Ins/Components" "$root/$APPDIR/Mix System Guides"
  cp -R "$src"/VST3/*.vst3 "$root/Library/Audio/Plug-Ins/VST3/"
  cp -R "$src"/AU/*.component "$root/Library/Audio/Plug-Ins/Components/"
  cp "$src/controls.txt" "$root/$APPDIR/Mix System Guides/$name - controls.txt"
  cp "$src/readme.txt" "$root/$APPDIR/Mix System Guides/$name - guide.txt"
  plugin_component "$dir" "$name" "$desc. Version $ver: VST3 and AU." "$ver" "$root"
done < versions-macOS.txt

# guides (always installed)
root=build-mac/root-guides; mkdir -p "$root/$APPDIR/Mix System Guides"
cp stage/macOS/Guides/* "$root/$APPDIR/Mix System Guides/"
plugin_component guides "Guides" "Overlord's guide and the Castle Danger Link protocol, next to each plugin's guide." "${PKG_VER:-1.0}" "$root" yes

# Overlord: its code and a universal uv, then the per-user setup
root=build-mac/root-overlord; mkdir -p "$root/Library/Application Support/Castle Danger"
cp -R stage/macOS/Overlord "$root/Library/Application Support/Castle Danger/"
OVER=$(sed -nE 's/^version = "([^"]+)"/\1/p' stage/macOS/Overlord/pyproject.toml | head -1)
script_component overlord "Overlord" "Lets Claude run Fender Studio Pro and the Mix System. Installs its own Python and libraries for you (needs the internet; without it, the first start finishes this) and makes ~/Music/Overlord/References and Bounces." "$OVER" postinstall-overlord "$root"
script_component claude "Connect Overlord to Claude" "Adds Overlord to the Claude app's settings (claude_desktop_config.json). A copy of that file is kept first. Quit and reopen Claude afterwards." "$OVER" postinstall-claude
script_component old "Remove the old Overlord" "Moves the Overlord you set up by hand in ~/overlord to the Trash, once Claude no longer uses it." "$OVER" postinstall-old

cat > build-mac/distribution.xml <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Castle Danger Mix System ${PKG_VER:-}</title>
    <organization>com.castledanger</organization>
    <welcome file="welcome.html" mime-type="text/html"/>
    <license file="license.txt"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="always" require-scripts="false" hostArchitectures="arm64,x86_64" rootVolumeOnly="true"/>
    <domains enable_localSystem="true"/>
    <volume-check><allowed-os-versions><os-version min="11.0"/></allowed-os-versions></volume-check>
    <choices-outline>
$outline    </choices-outline>
$choices$refs</installer-gui-script>
XML
SIGN=()
if [ -f build-sign/installer-identity ]; then SIGN=(--sign "$(cat build-sign/installer-identity)" --keychain "$(cat build-sign/keychain)" --timestamp); fi
productbuild --distribution build-mac/distribution.xml --resources build-mac/resources --package-path build-mac/pkgs ${SIGN[@]+"${SIGN[@]}"} "$OUT"
ls -la "$OUT"
if [ ${#SIGN[@]} -gt 0 ]; then pkgutil --check-signature "$OUT"; fi
