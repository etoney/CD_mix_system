#!/usr/bin/env bash
# Installs the pkg on the CI Mac as a person would (quarantined download, someone logged in),
# then checks the plugins, Overlord's setup, the Claude settings and the old-Overlord clean-up.
set -euo pipefail
PKG="Castle_Danger_Mix_System-macOS.pkg"
fail=0; err () { echo "::error::$*"; fail=1; }
# a Claude settings file with another server and an old hand-made Overlord, and that old copy
CFG="$HOME/Library/Application Support/Claude/claude_desktop_config.json"
mkdir -p "$(dirname "$CFG")" "$HOME/overlord"
printf '[project]\nname = "overlord"\n' > "$HOME/overlord/pyproject.toml"
cat > "$CFG" <<JSON
{ "mcpServers": {
    "other": { "command": "/bin/echo", "args": ["hi"] },
    "overlord": { "command": "/usr/local/bin/uv", "args": ["--directory", "$HOME/overlord", "run", "overlord"],
                  "env": { "OVERLORD_PORT_NAME": "Overlord" } } },
  "keepMe": true }
JSON
echo "console user: $(stat -f%Su /dev/console)  me: $(id -un)"
xattr -w com.apple.quarantine "0081;00000000;Safari;" "$PKG"
sudo installer -pkg "$PKG" -target / -verboseR
echo "---- install log"; cat "/Library/Logs/Castle Danger Mix System.log" || true; echo "----"

while read -r dir ver name; do
  [ -d "/Library/Audio/Plug-Ins/VST3/$name.vst3" ] || err "$name.vst3 missing"
  [ -d "/Library/Audio/Plug-Ins/Components/$name.component" ] || err "$name.component missing"
  [ -f "/Applications/Castle Danger Music Company/Mix System Guides/$name - controls.txt" ] || err "$name guide missing"
done < versions-macOS.txt
for b in /Library/Audio/Plug-Ins/VST3/*.vst3 /Library/Audio/Plug-Ins/Components/*.component; do
  if xattr -lr "$b" | grep -q quarantine; then err "$b still quarantined"; fi
  if [ "${HAVE_SIGNING:-}" = "true" ]; then
    codesign --verify --deep --strict "$b" || err "$b signature broken after install"
  fi
done
APP="/Library/Application Support/Castle Danger/Overlord"
[ -x "$APP/bin/overlord-mcp" ] || err "overlord-mcp missing"
echo "uv: $(lipo -archs "$APP/bin/uv")"
[ "$(stat -f%Su /dev/console)" = "$(id -un)" ] && ME=yes || ME=no
if [ "$ME" = yes ]; then
  [ -d "$HOME/Music/Overlord/References" ] && [ -d "$HOME/Music/Overlord/Bounces" ] || err "~/Music/Overlord folders missing"
  "$APP/bin/overlord-mcp" --check || err "Overlord isn't ready after the install"
  python3 - "$CFG" "$APP/bin/overlord-mcp" <<'PY' || fail=1
import json, sys
cfg = json.load(open(sys.argv[1])); o = cfg["mcpServers"]["overlord"]
assert o["command"] == sys.argv[2] and o["args"] == [], o
assert o.get("env") == {"OVERLORD_PORT_NAME": "Overlord"}, o
assert cfg["mcpServers"]["other"]["args"] == ["hi"] and cfg["keepMe"] is True, cfg
print("Claude settings: ok")
PY
  [ -f "$CFG.before-mix-system" ] || err "no copy of the Claude settings was kept"
  [ ! -e "$HOME/overlord" ] || err "the old ~/overlord is still there"
  ls "$HOME/.Trash" | grep -q "^overlord (old" || err "the old Overlord isn't in the Trash"
else
  echo "::warning::nobody is logged in at this runner's screen, so the per-user setup was skipped; running it as this user"
  "$APP/bin/overlord-mcp" --setup && "$APP/bin/overlord-mcp" --check || err "Overlord setup failed"
  /usr/bin/osascript -l JavaScript mac/overlord/connect-claude.js "$APP/bin/overlord-mcp"
  python3 - "$CFG" "$APP/bin/overlord-mcp" <<'PY' || fail=1
import json, sys
cfg = json.load(open(sys.argv[1])); o = cfg["mcpServers"]["overlord"]
assert o["command"] == sys.argv[2] and o.get("env") == {"OVERLORD_PORT_NAME": "Overlord"}, o
assert cfg["mcpServers"]["other"]["args"] == ["hi"] and cfg["keepMe"] is True, cfg
print("Claude settings: ok")
PY
fi
ls -la "/Applications/Castle Danger Music Company/Mix System Guides"
exit $fail
