#!/bin/bash
# Build "Batch Bounce.app" (macOS) or "Batch Bounce" (Linux) with PyInstaller.
# Use a python.org Python 3.11+ (it includes Tk). Output goes to dist/.
set -euo pipefail
cd "$(dirname "$0")"
python3 -m venv .build-venv
. .build-venv/bin/activate
pip install --upgrade pip py-ptsl pyinstaller
pyinstaller --noconfirm --clean --windowed --name "Batch Bounce" \
  --collect-all ptsl --collect-all grpc --hidden-import pt_batch_bounce \
  bounce_app.py
echo
echo "Built: $(pwd)/dist/Batch Bounce.app"
