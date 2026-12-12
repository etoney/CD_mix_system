#!/usr/bin/env bash
# Sends the signed .pkg to Apple's notary service and staples the ticket, so macOS opens it with no warning.
#   NOTARY_KEY_P8 (base64 of the App Store Connect API key .p8), NOTARY_KEY_ID, NOTARY_ISSUER_ID
set -euo pipefail
PKG="Castle_Danger_Mix_System-macOS.pkg"
KEY="$RUNNER_TEMP/notary.p8"
echo "$NOTARY_KEY_P8" | base64 --decode > "$KEY"
xcrun notarytool submit "$PKG" --key "$KEY" --key-id "$NOTARY_KEY_ID" --issuer "$NOTARY_ISSUER_ID" --wait --timeout 30m --output-format json | tee notary.json
STATUS=$(python3 -c "import json; print(json.load(open('notary.json'))['status'])")
ID=$(python3 -c "import json; print(json.load(open('notary.json'))['id'])")
echo "notary: $STATUS ($ID)"
if [ "$STATUS" != "Accepted" ]; then
  # Apple's reasons (which file, which problem) are only in this log
  xcrun notarytool log "$ID" --key "$KEY" --key-id "$NOTARY_KEY_ID" --issuer "$NOTARY_ISSUER_ID" notary-log.json || true
  cat notary-log.json 2>/dev/null || true
  python3 -c "import json; [print('::error file=' + str(i.get('path')) + '::' + str(i.get('message'))) for i in (json.load(open('notary-log.json')).get('issues') or [])]" 2>/dev/null || true
  rm -f "$KEY"; exit 1
fi
rm -f "$KEY"
xcrun stapler staple "$PKG"
xcrun stapler validate "$PKG"
spctl --assess --type install -vv "$PKG"
