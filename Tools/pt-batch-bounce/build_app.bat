@echo off
rem Build "Batch Bounce.exe" on Windows with PyInstaller.
rem Needs Python 3.11-3.13 from python.org (newer Pythons may lack grpcio wheels).
cd /d "%~dp0"
set "PY="
for %%v in (3.13 3.12 3.11) do if not defined PY (py -%%v -c "pass" >nul 2>&1 && set "PY=py -%%v")
if not defined PY set "PY=python"
echo Using %PY%
%PY% -m venv .build-venv || exit /b 1
call .build-venv\Scripts\activate.bat
python -m pip install --upgrade pip py-ptsl pyinstaller || exit /b 1
pyinstaller --noconfirm --clean --windowed --onefile --name "Batch Bounce" ^
  --collect-all ptsl --collect-all grpc --hidden-import pt_batch_bounce ^
  bounce_app.py || exit /b 1
echo.
echo Built: %cd%\dist\Batch Bounce.exe
