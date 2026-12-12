#!/usr/bin/env bash
# Lays out what the installers ship, from this repo and the plugin build:
#   bash installer/stage.sh <macOS|Windows> <folder with the built .vst3 / .component bundles>
# stage/<OS>/<Name>/{VST3,AU}/ + guides, versions-<OS>.txt ("<folder> <version> <name>"),
# and on macOS stage/macOS/Overlord/ (Overlord's code, its lock file and a universal uv).
set -euo pipefail
OS="$1"; BUILT="$(cd "$2" && pwd)"
HERE="$(cd "$(dirname "$0")" && pwd)"; REPO="$(cd "$HERE/.." && pwd)"
cd "$HERE"
rm -rf "stage/$OS"; mkdir -p "stage/$OS"; : > "versions-$OS.txt"
VER=$(sed -nE 's/^project\([^ ]+ VERSION ([0-9.]+).*/\1/p' "$REPO/CMakeLists.txt" | head -1)
[ -n "$VER" ] || VER=1.0.0
grep -v '^#' plugins.txt | while IFS= read -r line; do
  [ -n "$line" ] || continue
  dir=$(echo "$line" | awk -F'  +' '{print $1}'); bundle=$(echo "$line" | awk -F'  +' '{print $2}')
  name=$(echo "$line" | awk -F'  +' '{print $3}')
  dst="stage/$OS/$dir"; mkdir -p "$dst/VST3"
  [ -d "$BUILT/$bundle.vst3" ] || { echo "::error::$bundle.vst3 isn't in $BUILT"; exit 1; }
  cp -R "$BUILT/$bundle.vst3" "$dst/VST3/"
  if [ "$OS" = macOS ]; then
    [ -d "$BUILT/$bundle.component" ] || { echo "::error::$bundle.component isn't in $BUILT"; exit 1; }
    mkdir -p "$dst/AU"; cp -R "$BUILT/$bundle.component" "$dst/AU/"
  fi
  cp "$REPO/plugins/$dir/controls.txt" "$dst/controls.txt"
  cp "$REPO/plugins/$dir/readme.txt" "$dst/readme.txt"
  echo "$dir $VER $name" >> "versions-$OS.txt"
done
mkdir -p "stage/$OS/Guides"
cp "$REPO/docs/link-protocol.md" "stage/$OS/Guides/Castle Danger Link protocol.md"
if [ "$OS" = macOS ]; then
  O="stage/macOS/Overlord"; mkdir -p "$O/bin"
  cp -R "$REPO/overlord/src" "$REPO/overlord/pyproject.toml" "$REPO/overlord/README.md" "$O/"
  find "$O" -name __pycache__ -prune -exec rm -rf {} +
  cp mac/overlord/overlord-mcp "$O/bin/"; chmod +x "$O/bin/overlord-mcp"
  cp "$REPO/overlord/README.md" "stage/macOS/Guides/Overlord - README.md"
  # a universal uv, so the same installer works on Apple Silicon and Intel
  # (UV_VERSION pins one; otherwise the newest release)
  if [ -n "${UV_VERSION:-}" ]; then URL="https://github.com/astral-sh/uv/releases/download/$UV_VERSION"
  else URL="https://github.com/astral-sh/uv/releases/latest/download"; fi
  t=$(mktemp -d)
  for a in aarch64 x86_64; do
    curl -fsSL -o "$t/$a.tgz" "$URL/uv-$a-apple-darwin.tar.gz"
    mkdir -p "$t/$a" && tar -xzf "$t/$a.tgz" -C "$t/$a" --strip-components 1
  done
  lipo -create -output "$O/bin/uv" "$t/aarch64/uv" "$t/x86_64/uv"
  chmod +x "$O/bin/uv"; rm -rf "$t"
  echo "$("$O/bin/uv" --version): $(lipo -archs "$O/bin/uv")"
  # the exact library versions Overlord was tested with: the repo's lock file, or a fresh one
  if [ -f "$REPO/overlord/uv.lock" ]; then cp "$REPO/overlord/uv.lock" "$O/"
  else "$O/bin/uv" lock --project "$O"; fi
  echo "Overlord $(sed -nE 's/^version = "([^"]+)"/\1/p' "$REPO/overlord/pyproject.toml" | head -1) bundled"
fi
cat "versions-$OS.txt"
