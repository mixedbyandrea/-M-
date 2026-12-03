#!/bin/bash
# Build "Batch Bounce.app" (macOS) or "Batch Bounce" (Linux) with PyInstaller.
# Use a python.org Python 3.11-3.13 (it includes Tk). Output goes to dist/.
set -euo pipefail
cd "$(dirname "$0")"
PY=python3
for v in 3.13 3.12 3.11; do command -v python$v >/dev/null && { PY=python$v; break; }; done
echo "Using $($PY --version)"
$PY -m venv .build-venv
. .build-venv/bin/activate
pip install --upgrade pip py-ptsl pyinstaller
pyinstaller --noconfirm --clean --windowed --name "Batch Bounce" \
  --collect-all ptsl --collect-all grpc --hidden-import pt_batch_bounce \
  bounce_app.py
echo
echo "Built: $(pwd)/dist/Batch Bounce.app"
