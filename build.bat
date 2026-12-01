@echo off
REM ==========================================================
REM  Compila el juego con MSVC + raylib 5.5 (sin abrir Visual Studio)
REM  Uso: doble clic en build.bat  (genera bin\ZonaZ.exe)
REM ==========================================================
setlocal
cd /d "%~dp0"
if defined VCINSTALLDIR goto compile

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR if exist "%ProgramFiles%\Microsoft Visual Studio\18\Insiders\VC\Auxiliary\Build\vcvars64.bat" set "VSDIR=%ProgramFiles%\Microsoft Visual Studio\18\Insiders"
if not defined VSDIR if exist "%ProgramFiles%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" set "VSDIR=%ProgramFiles%\Microsoft Visual Studio\2022\Community"
if not defined VSDIR goto novs
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul

:compile
set "RL=libs\raylib-5.5_win64_msvc16"
if not exist bin mkdir bin
if not exist bin\obj mkdir bin\obj

cl /nologo /std:c++17 /O2 /EHsc /MD /W3 /wd4244 /wd4305 /wd4267 /wd4996 /utf-8 /I"%RL%\include" /Fo"bin\obj\\" src\*.cpp /Fe"bin\ZonaZ.exe" /link /LIBPATH:"%RL%\lib" raylib.lib opengl32.lib gdi32.lib winmm.lib user32.lib shell32.lib /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup
if errorlevel 1 goto fail

REM el .exe carga los recursos desde la carpeta assets de la raiz del proyecto
echo.
echo Listo: bin\ZonaZ.exe
endlocal
exit /b 0

:novs
echo No se encontro Visual Studio con C++. Instala la carga "Desarrollo para el escritorio con C++".
exit /b 1

:fail
echo.
echo *** ERROR DE COMPILACION ***
exit /b 1
