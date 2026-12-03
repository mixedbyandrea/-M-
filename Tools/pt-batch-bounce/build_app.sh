#!/bin/bash
# Build "Batch Bounce.app" and a drag-to-install "Batch Bounce.dmg" (macOS)
# with PyInstaller. Use a python.org Python 3.11-3.13 (it includes Tk).
# Output goes to dist/.  Optional: DMG_NAME=... to name the disk image.
set -euo pipefail
cd "$(dirname "$0")"
PY=python3
for v in 3.13 3.12 3.11; do command -v python$v >/dev/null && { PY=python$v; break; }; done
echo "Using $($PY --version)"
$PY -m venv .build-venv
. .build-venv/bin/activate
pip install --upgrade pip py-ptsl pyinstaller
pyinstaller --noconfirm --clean --windowed --name "Batch Bounce" \
  --osx-bundle-identifier com.mixedbyandrea.batchbounce \
  --collect-all ptsl --collect-all grpc --hidden-import pt_batch_bounce \
  bounce_app.py

if [[ "$(uname)" != "Darwin" ]]; then
  echo; echo "Built: $(pwd)/dist/Batch Bounce"; exit 0
fi

# ---- Disk image: the app plus an Applications shortcut to drag it onto.
APP="dist/Batch Bounce.app"
codesign --force --deep --sign - "$APP"          # ad-hoc signature
DMG="dist/${DMG_NAME:-Batch Bounce}.dmg"
STAGE="$(mktemp -d)"
cp -R "$APP" "$STAGE/"
ln -s /Applications "$STAGE/Applications"
cat > "$STAGE/Read Me First.txt" <<'TXT'
Batch Bounce - install

1. Drag "Batch Bounce" onto the Applications folder.
2. Open it from Applications. The app is not signed with an Apple
   Developer ID, so the first time macOS will block it:
   - Open System Settings > Privacy & Security, scroll down and
     click "Open Anyway" next to Batch Bounce, then confirm.
   (On older macOS: right-click the app and choose Open.)
3. Open Pro Tools with your session loaded before starting Batch Bounce.
   If Pro Tools asks whether to allow the connection, allow it.
TXT
rm -f "$DMG"
hdiutil create -volname "Batch Bounce" -srcfolder "$STAGE" -ov -format UDZO "$DMG"
rm -rf "$STAGE"
echo
echo "Built: $(pwd)/$APP"
echo "Built: $(pwd)/$DMG"
