@echo off
setlocal
if /i "%~1"=="test" set "RUN_TESTS=1"
if /i "%~1"=="all" set "RUN_TESTS=1"
if defined VSCMD_VER goto compile
set "finder=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%finder%" goto missing
for /f "usebackq tokens=*" %%i in (`"%finder%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%i"
if not defined VSROOT goto missing
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
:compile
if not defined BUILD_DIR set "BUILD_DIR=%~dp0build"
if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%" || exit /b 1
pushd "%BUILD_DIR%" || exit /b 1
call :build "%~1"
set "result=%errorlevel%"
popd
exit /b %result%

:build
set "FLAGS=/nologo /std:c++17 /utf-8 /MT /EHsc /O2 /W4 /DNOMINMAX /DUNICODE /D_UNICODE"
set "LIBS=user32.lib gdi32.lib shell32.lib advapi32.lib ole32.lib mfplat.lib mfreadwrite.lib mfuuid.lib"
if /i "%~1"=="tests-only" goto tests

cl %FLAGS% "%~dp0src\Main.cpp" "%~dp0src\Settings.cpp" "%~dp0src\Video.cpp" ^
 /Fe:ForestEngine.exe %LIBS% comdlg32.lib ^
 /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED /MANIFESTINPUT:"%~dp0src\compat.xml" || exit /b 1
if not defined RUN_TESTS exit /b 0

:tests
if /i "%~1"=="tests-only" (
    cl %FLAGS% /Zs "%~dp0src\Main.cpp" "%~dp0src\Settings.cpp" || exit /b 1
)
cl %FLAGS% "%~dp0tests\RenderTest.cpp" /Fe:RenderTest.exe user32.lib gdi32.lib || exit /b 1
RenderTest.exe || exit /b 1
echo Four scenes passed.
if /i "%~1"=="test" exit /b 0

cl %FLAGS% "%~dp0tests\VideoTest.cpp" "%~dp0src\Video.cpp" "%~dp0src\Settings.cpp" ^
 /Fe:VideoTest.exe %LIBS% || exit /b 1
VideoTest.exe || exit /b 1
exit /b 0

:missing
echo Install Visual Studio Build Tools with Desktop development with C++.
exit /b 1
