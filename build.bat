@echo off
setlocal
cd /d "%~dp0"

if not exist bin mkdir bin
if not exist obj mkdir obj

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath > obj\vs.txt
set /p "VS=" < obj\vs.txt
if not defined VS (
    echo Visual Studio C++ tools were not found.
    exit /b 1
)

set "COMMON=/nologo /std:c++17 /O2 /MT /EHsc /DUNICODE /D_UNICODE"

call "%VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x86 -host_arch=x64
cl %COMMON% /LD /Foobj\NoPause32.obj src\NoPause.cpp /link /OUT:bin\NoPause32.dll /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF user32.lib
if errorlevel 1 goto error
cl %COMMON% /DNOPAUSE_HELPER /Foobj\Injector32.obj src\Injector.cpp /link /OUT:obj\NoPauseInjector32.exe /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF shell32.lib
if errorlevel 1 goto error

call "%VS%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=amd64 -host_arch=x64
cl %COMMON% /LD /Foobj\NoPause64.obj src\NoPause.cpp /link /OUT:bin\NoPause64.dll /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF user32.lib
if errorlevel 1 goto error
cl %COMMON% /c /Foobj\Injector64.obj src\Injector.cpp
if errorlevel 1 goto error
cl %COMMON% /c /Foobj\NoPauseGui.obj src\NoPauseGui.cpp
if errorlevel 1 goto error
rc /nologo /foobj\NoPauseResources.res src\NoPauseResources.rc
if errorlevel 1 goto error
cl /nologo /Fe:bin\NoPause.exe obj\NoPauseGui.obj obj\Injector64.obj obj\NoPauseResources.res /link /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF user32.lib gdi32.lib
if errorlevel 1 goto error

echo Built bin\NoPause.exe, NoPause32.dll and NoPause64.dll
exit /b 0

:error
echo Build failed.
exit /b 1
