@echo off
setlocal
rem Lunex Engine: prepares everything on a new machine (tools, libraries, solution, first build).
rem   Setup.bat [--config Debug^|Release^|Dist] [--no-build] [--no-dlss]
cd /d "%~dp0"

rem Python runs the setup: installed with winget when missing
set "PY="
py -3 -c "import sys; sys.exit(sys.version_info < (3, 8))" >nul 2>&1 && set "PY=py -3"
if not defined PY where python >nul 2>&1 && python -c "import sys; sys.exit(sys.version_info < (3, 8))" >nul 2>&1 && set "PY=python"
if not defined PY (
    echo Python 3 no esta instalado: instalando con winget...
    winget install -e --id Python.Python.3.12 --silent --accept-package-agreements --accept-source-agreements
    if exist "%LOCALAPPDATA%\Programs\Python\Python312\python.exe" set "PY="%LOCALAPPDATA%\Programs\Python\Python312\python.exe""
    if exist "%ProgramFiles%\Python312\python.exe" set "PY="%ProgramFiles%\Python312\python.exe""
)
if not defined PY (
    echo ERROR: no se pudo instalar Python 3. Instalalo desde https://www.python.org y vuelve a ejecutar Setup.bat
    pause
    exit /b 1
)

%PY% scripts\setup\setup.py %*
set "RESULT=%ERRORLEVEL%"
echo.
if "%RESULT%"=="0" (echo Setup terminado.) else (echo Setup fallo: mira el mensaje de arriba.)
if not defined LUNEX_SETUP_NO_PAUSE pause
exit /b %RESULT%
