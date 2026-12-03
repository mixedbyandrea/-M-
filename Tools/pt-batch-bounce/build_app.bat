@echo off
rem Build "Batch Bounce.exe" on Windows with PyInstaller (needs Python 3.11+ from python.org).
cd /d "%~dp0"
py -3 -m venv .build-venv || exit /b 1
call .build-venv\Scripts\activate.bat
python -m pip install --upgrade pip py-ptsl pyinstaller || exit /b 1
pyinstaller --noconfirm --clean --windowed --onefile --name "Batch Bounce" ^
  --collect-all ptsl --collect-all grpc --hidden-import pt_batch_bounce ^
  bounce_app.py || exit /b 1
echo.
echo Built: %cd%\dist\Batch Bounce.exe
